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

#pragma once

#include <map>
#include <wx/string.h>

class BOARD;
class PROJECT;
class PROGRESS_REPORTER;

/**
 * Restoring JLC/EasyEDA 3D models that a project does not keep in version control.
 *
 * Footprints imported from JLC carry a hidden "JLC_3DModel" field holding the EasyEDA model id,
 * and reference their STEP as ${KIPRJMOD}/JLC-PARTS/JLC.3dshapes/<name>.step.  Projects ignore
 * that folder in git, so a fresh clone has the ids but not the files.  These helpers find the
 * missing files and download them again from EasyEDA's model CDN.
 */

/// A missing STEP file (absolute path) and the EasyEDA model id it can be fetched with.
using JLC_MISSING_MODELS = std::map<wxString, wxString>;

struct JLC_MODEL_RESTORE_RESULT
{
    int      restored = 0;
    int      failed = 0;
    bool     cancelled = false;
    wxString firstError;
};

/**
 * Collect the STEP files referenced by the board's JLC footprints that do not exist on disk.
 *
 * Only models whose resolved path lies inside the project folder and ends in .step/.stp are
 * returned, so restoring can never write outside the project.
 */
JLC_MISSING_MODELS FindMissingJlcModels( const BOARD& aBoard, const PROJECT& aProject );

/**
 * Download each missing model.  A file is written only if the reply is a STEP file, and is
 * written to a temporary name first so an interrupted download never leaves a partial model.
 * Stops early if EasyEDA cannot be reached or refuses requests.
 */
JLC_MODEL_RESTORE_RESULT RestoreJlcModels( const JLC_MISSING_MODELS& aMissing,
                                           PROGRESS_REPORTER*        aReporter );
