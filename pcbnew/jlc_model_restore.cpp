/*
 * This program source code file is part of KiCad, a free EDA CAD application.
 *
 * Copyright The KiCad Developers, see AUTHORS.txt for contributors.
 *
 * This program is free software: you can redistribute it and/or modify it
 * under the terms of the GNU General Public License as published by the
 * Free Software Foundation, either version 3 of the License, or (at your
 * option) any later version.
 *
 * This program is distributed in the hope that it will be useful, but
 * WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
 * General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License along
 * with this program.  If not, see <http://www.gnu.org/licenses/>.
 */

// kicad_curl_easy.h must be included before any wxWidgets header
#include <kicad_curl/kicad_curl_easy.h>

#include "jlc_model_restore.h"

#include <board.h>
#include <common.h>
#include <footprint.h>
#include <pcb_field.h>
#include <progress_reporter.h>
#include <project.h>

#include <wx/ffile.h>
#include <wx/filefn.h>
#include <wx/filename.h>
#include <wx/intl.h>
#include <wx/regex.h>


/// Hidden footprint field written by the EasyEDA importer (see pcb_io_easyeda_parser.cpp)
static const wxString JLC_MODEL_ID_FIELD = wxS( "JLC_3DModel" );

static const wxString JLC_STEP_URL = wxS( "https://modules.easyeda.com/qAxj6KHrDKw4blvCG8QJPs7Y/%s" );

// EasyEDA's CDN rejects requests that do not look like they come from a browser
static const char* JLC_USER_AGENT = "Mozilla/5.0 (Macintosh; Intel Mac OS X 10_15_7) AppleWebKit/537.36 "
                                    "(KHTML, like Gecko) Chrome/126.0 Safari/537.36";

static const char STEP_MAGIC[] = "ISO-10303-21";


static bool isInside( const wxFileName& aFile, const wxString& aDir )
{
    const wxString sep( wxFileName::GetPathSeparator() );
    wxString       dir = aDir;

    if( !dir.EndsWith( sep ) )
        dir += sep;

    return aFile.GetFullPath().StartsWith( dir );
}


JLC_MISSING_MODELS FindMissingJlcModels( const BOARD& aBoard, const PROJECT& aProject )
{
    static const wxRegEx modelId( wxS( "^[0-9a-fA-F]{32}$" ) );

    JLC_MISSING_MODELS missing;
    wxFileName         projectDir = wxFileName::DirName( aProject.GetProjectPath() );

    if( aProject.GetProjectPath().IsEmpty() )
        return missing;

    projectDir.Normalize( wxPATH_NORM_DOTS | wxPATH_NORM_ABSOLUTE );

    for( const FOOTPRINT* footprint : aBoard.Footprints() )
    {
        const PCB_FIELD* idField = footprint->GetField( JLC_MODEL_ID_FIELD );

        if( !idField )
            continue;

        wxString id = idField->GetText();
        id.Trim( true ).Trim( false );

        if( !modelId.Matches( id ) )
            continue;

        for( const FP_3DMODEL& model : footprint->Models() )
        {
            wxFileName file( ExpandEnvVarSubstitutions( model.m_Filename, &aProject ) );
            wxString   ext = file.GetExt().Lower();

            if( ext != wxS( "step" ) && ext != wxS( "stp" ) )
                continue;

            if( !file.IsAbsolute() )
                file.MakeAbsolute( projectDir.GetPath() );

            file.Normalize( wxPATH_NORM_DOTS | wxPATH_NORM_ABSOLUTE );

            if( !isInside( file, projectDir.GetPath() ) || file.FileExists() )
                continue;

            missing.emplace( file.GetFullPath(), id.Lower() );
        }
    }

    return missing;
}


/// Returns false when the remaining downloads should not be tried (no network, rate limited).
static bool fetchModel( const wxString& aId, const wxFileName& aFile, wxString& aError, bool& aFatal )
{
    KICAD_CURL_EASY curl;

    curl.SetURL( wxString::Format( JLC_STEP_URL, aId ).ToStdString() );
    curl.SetUserAgent( JLC_USER_AGENT );
    curl.SetFollowRedirects( true );
    curl.SetConnectTimeout( 15 );
    curl.SetStallTimeout( 1, 30 );

    int result = curl.Perform();
    aFatal = false;

    if( result != 0 )
    {
        aError = wxString::Format( _( "Could not reach EasyEDA: %s" ), curl.GetErrorText( result ) );
        aFatal = true;
        return false;
    }

    int status = curl.GetResponseStatusCode();

    if( status == 403 || status == 429 )
    {
        aError = wxString::Format( _( "EasyEDA refused the request (HTTP %d); try again in a few "
                                      "minutes." ), status );
        aFatal = true;
        return false;
    }

    if( status != 200 )
    {
        aError = wxString::Format( _( "EasyEDA answered HTTP %d for model %s." ), status, aId );
        return false;
    }

    const std::string& body = curl.GetBuffer();

    if( body.compare( 0, sizeof( STEP_MAGIC ) - 1, STEP_MAGIC ) != 0 )
    {
        aError = wxString::Format( _( "EasyEDA did not return a STEP file for model %s." ), aId );
        return false;
    }

    wxFileName dir = wxFileName::DirName( aFile.GetPath() );

    if( !dir.DirExists() && !dir.Mkdir( wxS_DIR_DEFAULT, wxPATH_MKDIR_FULL ) )
    {
        aError = wxString::Format( _( "Unable to create '%s'." ), dir.GetPath() );
        return false;
    }

    wxString tmpPath = aFile.GetFullPath() + wxS( ".part" );

    {
        wxFFile tmp( tmpPath, wxS( "wb" ) );

        if( !tmp.IsOpened() || tmp.Write( body.data(), body.size() ) != body.size() || !tmp.Close() )
        {
            wxRemoveFile( tmpPath );
            aError = wxString::Format( _( "Unable to write '%s'." ), aFile.GetFullPath() );
            return false;
        }
    }

    if( !wxRenameFile( tmpPath, aFile.GetFullPath(), false ) )
    {
        wxRemoveFile( tmpPath );
        aError = wxString::Format( _( "Unable to write '%s'." ), aFile.GetFullPath() );
        return false;
    }

    return true;
}


JLC_MODEL_RESTORE_RESULT RestoreJlcModels( const JLC_MISSING_MODELS& aMissing,
                                           PROGRESS_REPORTER*        aReporter )
{
    JLC_MODEL_RESTORE_RESULT result;

    if( aReporter )
        aReporter->SetMaxProgress( (int) aMissing.size() );

    for( const auto& [path, id] : aMissing )
    {
        wxFileName file( path );

        if( aReporter )
        {
            aReporter->Report( wxString::Format( _( "Downloading 3D model %s" ), file.GetFullName() ) );

            if( !aReporter->KeepRefreshing() )
            {
                result.cancelled = true;
                break;
            }
        }

        wxString error;
        bool     fatal = false;

        if( fetchModel( id, file, error, fatal ) )
        {
            result.restored++;
        }
        else
        {
            result.failed++;

            if( result.firstError.IsEmpty() )
                result.firstError = error;

            if( fatal )
                break;
        }

        if( aReporter )
            aReporter->AdvanceProgress();
    }

    return result;
}
