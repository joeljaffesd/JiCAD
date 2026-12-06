/*
 * This program source code file is part of KICAD, a free EDA CAD application.
 *
 * Copyright (C) 2020 CERN
 * Copyright The KiCad Developers, see AUTHORS.txt for contributors.
 * @author Maciej Suminski <maciej.suminski@cern.ch>
 *
 * This program is free software; you can redistribute it and/or
 * modify it under the terms of the GNU General Public License
 * as published by the Free Software Foundation; either version 3
 * of the License, or (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program.  If not, see <https://www.gnu.org/licenses/>.
 */

#include "sch_properties_panel.h"

#include <dialog_symbol_properties.h>
#include <font/fontconfig.h>
#include <pgm_base.h>
#include <common.h>
#include <confirm.h>
#include <connection_graph.h>
#include <properties/pg_cell_renderer.h>
#include <properties/pg_editors.h>
#include <properties/pg_properties.h>
#include <properties/property_mgr.h>
#include <properties/property.h>
#include <sch_commit.h>
#include <sch_edit_frame.h>
#include <sch_sheet.h>
#include <symbol_edit_frame.h>
#include <symbol_viewer_frame.h>
#include <schematic.h>
#include <sch_symbol.h>
#include <lib_symbol.h>
#include <sch_line.h>
#include <sch_junction.h>
#include <sch_field.h>
#include <part_parameters.h>
#include <pin_map.h>
#include <template_fieldnames.h>
#include <settings/color_settings.h>
#include <string_utils.h>
#include <tool/tool_manager.h>
#include <tools/sch_actions.h>
#include <tools/sch_selection_tool.h>
#include <wildcards_and_files_ext.h>
#include <wx_filename.h>

#include <wx/renderer.h>
#include <wx/settings.h>


/**
 * The "show on schematic" checkbox drawn at the start of the label of a row holding a symbol field:
 * a part parameter, or any other field (Reference, Value, Footprint, LCSC, ...), as EasyEDA shows
 * one against every attribute.  The label cell
 * records where it drew the box, so a click there can be told apart from a click on the label.
 */
class PART_PARAM_SHOW_CHECK
{
public:
    enum STATE
    {
        NO_VALUE,   ///< nothing to show: the parameter is empty
        HIDDEN,
        SHOWN,
        MIXED       ///< shown on some of the selected symbols only
    };

    virtual ~PART_PARAM_SHOW_CHECK() = default;

    STATE m_ShowState = NO_VALUE;
    int   m_BoxLeft = 0;  ///< horizontal extent of the box in grid coordinates, set when drawn
    int   m_BoxRight = -1;
};


class PART_PARAM_LABEL_RENDERER : public PG_CELL_RENDERER
{
public:
    bool Render( wxDC& aDC, const wxRect& aRect, const wxPropertyGrid* aGrid, wxPGProperty* aProperty,
                 int aColumn, int aItem, int aFlags ) const override
    {
        PART_PARAM_SHOW_CHECK* check = dynamic_cast<PART_PARAM_SHOW_CHECK*>( aProperty );

        if( aColumn != 0 || !check )
            return PG_CELL_RENDERER::Render( aDC, aRect, aGrid, aProperty, aColumn, aItem, aFlags );

        wxWindow*    grid = const_cast<wxPropertyGrid*>( aGrid );
        const wxSize box = wxRendererNative::Get().GetCheckBoxSize( grid );
        const int    pad = aGrid->FromDIP( 3 );

        wxRect labelRect = aRect;
        labelRect.x += box.x + 2 * pad;
        labelRect.width -= box.x + 2 * pad;

        // Paint the strip the box sits in, which the label renderer below leaves alone
        wxColour bg = ( aFlags & Selected ) ? aGrid->GetSelectionBackgroundColour()
                                            : aProperty->GetCell( 0 ).GetBgCol();

        if( !bg.IsOk() )
            bg = aGrid->GetCellBackgroundColour();

        aDC.SetPen( *wxTRANSPARENT_PEN );
        aDC.SetBrush( wxBrush( bg ) );
        aDC.DrawRectangle( aRect.x, aRect.y, labelRect.x - aRect.x, aRect.height );

        bool ret = PG_CELL_RENDERER::Render( aDC, labelRect, aGrid, aProperty, aColumn, aItem, aFlags );

        wxRect boxRect( aRect.x + pad, aRect.y + ( aRect.height - box.y ) / 2, box.x, box.y );

        if( check->m_ShowState == PART_PARAM_SHOW_CHECK::NO_VALUE )
        {
            // Nothing to show.  The native renderer's disabled box is indistinguishable from an
            // enabled one in some themes (Windows dark mode), so draw a dimmed box in the colours
            // the grid uses for disabled text, which follow the theme.
            wxColour fg = aGrid->GetCellDisabledTextColour();

            if( !fg.IsOk() )
                fg = wxSystemSettings::GetColour( wxSYS_COLOUR_GRAYTEXT );

            const int    radius = aGrid->FromDIP( 2 );
            const double mix = 0.25;
            wxColour     fill( wxColour::AlphaBlend( fg.Red(), bg.Red(), mix ),
                               wxColour::AlphaBlend( fg.Green(), bg.Green(), mix ),
                               wxColour::AlphaBlend( fg.Blue(), bg.Blue(), mix ) );

            aDC.SetPen( wxPen( fg, aGrid->FromDIP( 1 ) ) );
            aDC.SetBrush( wxBrush( fill ) );
            aDC.DrawRoundedRectangle( boxRect.Deflate( aGrid->FromDIP( 1 ) ), radius );
        }
        else
        {
            int flags = 0;

            switch( check->m_ShowState )
            {
            case PART_PARAM_SHOW_CHECK::SHOWN: flags = wxCONTROL_CHECKED;      break;
            case PART_PARAM_SHOW_CHECK::MIXED: flags = wxCONTROL_UNDETERMINED; break;
            default:                                                           break;
            }

            wxRendererNative::Get().DrawCheckBox( grid, aDC, boxRect, flags );
        }

        check->m_BoxLeft = aRect.x;
        check->m_BoxRight = boxRect.GetRight() + pad;

        return ret;
    }
};


static PART_PARAM_LABEL_RENDERER* partParamLabelRenderer()
{
    // wxPropertyGrid does not take ownership of renderers returned by GetCellRenderer()
    static PART_PARAM_LABEL_RENDERER s_renderer;
    return &s_renderer;
}


/// A free-text part parameter
class PGPROPERTY_PART_PARAM_TEXT : public wxStringProperty, public PART_PARAM_SHOW_CHECK
{
public:
    wxPGCellRenderer* GetCellRenderer( int aColumn ) const override
    {
        return aColumn == 0 ? partParamLabelRenderer() : wxStringProperty::GetCellRenderer( aColumn );
    }
};


/// Any other symbol field, edited as a plain string row is
class PGPROPERTY_FIELD_STRING : public PGPROPERTY_STRING, public PART_PARAM_SHOW_CHECK
{
public:
    wxPGCellRenderer* GetCellRenderer( int aColumn ) const override
    {
        return aColumn == 0 ? partParamLabelRenderer() : PGPROPERTY_STRING::GetCellRenderer( aColumn );
    }
};


/// The field \a aRowName stands for on \a aSymbol: a part parameter's field, or the field so named
static SCH_FIELD* fieldForRow( SCH_SYMBOL& aSymbol, const PROPERTY_BASE* aProperty, const wxString& aRowName )
{
    if( const PART_PARAM_DEF* param = GetPartParamDef( aProperty ) )
        return FindPartParamField( aSymbol, *param );

    if( SCH_FIELD* field = aSymbol.GetField( aRowName ) )
        return field;

    return aSymbol.FindFieldCaseInsensitive( aRowName );
}


/**
 * A part parameter with suggested values; other text can still be typed.  A string property with a
 * combo box rather than a wxEditEnumProperty, which turns typed text matching one of the choices into
 * that choice's index ("1%" would be stored as "5").
 */
class PGPROPERTY_PART_PARAM_CHOICE : public wxStringProperty, public PART_PARAM_SHOW_CHECK
{
public:
    PGPROPERTY_PART_PARAM_CHOICE( const wxPGChoices& aChoices )
    {
        SetChoices( aChoices );
        SetEditor( wxPGEditor_ComboBox );
    }

    wxPGCellRenderer* GetCellRenderer( int aColumn ) const override
    {
        return aColumn == 0 ? partParamLabelRenderer() : wxStringProperty::GetCellRenderer( aColumn );
    }
};


bool SCH_PROPERTIES_PANEL::m_selContainsJunctions;
bool SCH_PROPERTIES_PANEL::m_selContainsWiresOrBuses;

SCH_PROPERTIES_PANEL::SCH_PROPERTIES_PANEL( wxWindow* aParent, SCH_BASE_FRAME* aFrame ) :
        PROPERTIES_PANEL( aParent, aFrame ),
        m_frame( aFrame ),
        m_propMgr( PROPERTY_MANAGER::Instance() ),
        m_unitEditorInstance( nullptr ),
        m_checkboxEditorInstance( nullptr ),
        m_colorEditorInstance( nullptr ),
        m_fpEditorInstance( nullptr ),
        m_urlEditorInstance( nullptr )
{
    addCategoryButton( _HKI( "Fields" ), _( "Add Field" ), BITMAPS::small_plus,
                       [this]()
                       {
                           addBlankField();
                       } );

    addCategoryButton( _HKI( "Custom Properties" ), _( "Add Custom Property" ), BITMAPS::small_plus,
                       [this]()
                       {
                           addBlankCustomProperty();
                       } );

    addCategoryButton(
            _HKI( "Pin Map" ), _( "Edit Pin Map..." ), BITMAPS::small_edit,
            [this]()
            {
                onEditPinMap();
            },
            [this]()
            {
                return m_frame->IsType( FRAME_SCH ) && getSinglePinMappedSymbol() != nullptr;
            },
            /* aForceCategory */ true );

    // A click on a part parameter's checkbox shows or hides the parameter on the schematic.  Bound
    // dynamically, so it runs before the grid's own handling of the click.
    m_grid->Bind( wxEVT_LEFT_DOWN, &SCH_PROPERTIES_PANEL::onGridLeftDown, this );

    m_propMgr.Rebuild();
    bool found = false;

    wxASSERT( wxPGGlobalVars );

    wxString editorKey = PG_UNIT_EDITOR::BuildEditorName( m_frame );

    auto it = wxPGGlobalVars->m_mapEditorClasses.find( editorKey );

    if( it != wxPGGlobalVars->m_mapEditorClasses.end() )
    {
        m_unitEditorInstance = static_cast<PG_UNIT_EDITOR*>( it->second );
        m_unitEditorInstance->UpdateFrame( m_frame );
        found = true;
    }

    if( !found )
    {
        PG_UNIT_EDITOR* new_editor = new PG_UNIT_EDITOR( m_frame );
        m_unitEditorInstance = static_cast<PG_UNIT_EDITOR*>( wxPropertyGrid::RegisterEditorClass( new_editor ) );
    }

    it = wxPGGlobalVars->m_mapEditorClasses.find( PG_CHECKBOX_EDITOR::EDITOR_NAME );

    if( it == wxPGGlobalVars->m_mapEditorClasses.end() )
    {
        PG_CHECKBOX_EDITOR* cbEditor = new PG_CHECKBOX_EDITOR();
        m_checkboxEditorInstance = static_cast<PG_CHECKBOX_EDITOR*>( wxPropertyGrid::RegisterEditorClass( cbEditor ) );
    }
    else
    {
        m_checkboxEditorInstance = static_cast<PG_CHECKBOX_EDITOR*>( it->second );
    }

    it = wxPGGlobalVars->m_mapEditorClasses.find( PG_COLOR_EDITOR::EDITOR_NAME );

    if( it == wxPGGlobalVars->m_mapEditorClasses.end() )
    {
        PG_COLOR_EDITOR* colorEditor = new PG_COLOR_EDITOR();
        m_colorEditorInstance = static_cast<PG_COLOR_EDITOR*>( wxPropertyGrid::RegisterEditorClass( colorEditor ) );
    }
    else
    {
        m_colorEditorInstance = static_cast<PG_COLOR_EDITOR*>( it->second );
    }

    auto netlistCallback = [this]()
    {
        SCH_SELECTION& sel = m_frame->GetToolManager()->GetTool<SCH_SELECTION_TOOL>()->GetSelection();
        LIB_SYMBOL*    libSymbol = nullptr;

        for( EDA_ITEM* item : sel )
        {
            if( item->Type() == SCH_SYMBOL_T )
            {
                SCH_SYMBOL* symbol = static_cast<SCH_SYMBOL*>( item );

                if( !libSymbol )
                    libSymbol = symbol->GetLibSymbolRef().get();
                else if( libSymbol != symbol->GetLibSymbolRef().get() )
                    return std::string( "" );
            }
        }

        if( !libSymbol )
            return std::string( "" );

        wxString      symbolNetlist;
        wxArrayString pins;

        for( SCH_PIN* pin : libSymbol->GetGraphicalPins( 0 /* all units */, 1 /* single bodyStyle */ ) )
            pins.push_back( pin->GetNumber() + ' ' + pin->GetShownName() );

        if( !pins.IsEmpty() )
            symbolNetlist << EscapeString( wxJoin( pins, '\t' ), CTX_LINE );

        symbolNetlist << wxS( "\r" );

        wxArrayString fpFilters = libSymbol->GetFPFilters();

        if( !fpFilters.IsEmpty() )
            symbolNetlist << EscapeString( wxJoin( fpFilters, ' ' ), CTX_LINE );

        symbolNetlist << wxS( "\r" );

        return symbolNetlist.ToStdString();
    };

    it = wxPGGlobalVars->m_mapEditorClasses.find( PG_FPID_EDITOR::BuildEditorName( m_frame ) );

    if( it != wxPGGlobalVars->m_mapEditorClasses.end() )
    {
        m_fpEditorInstance = static_cast<PG_FPID_EDITOR*>( it->second );
        m_fpEditorInstance->UpdateFrame( m_frame );
        m_fpEditorInstance->UpdateCallback( netlistCallback );
    }
    else
    {
        PG_FPID_EDITOR* fpEditor = new PG_FPID_EDITOR( m_frame, netlistCallback );
        m_fpEditorInstance = static_cast<PG_FPID_EDITOR*>( wxPropertyGrid::RegisterEditorClass( fpEditor ) );
    }

    it = wxPGGlobalVars->m_mapEditorClasses.find( PG_URL_EDITOR::BuildEditorName( m_frame ) );

    if( it != wxPGGlobalVars->m_mapEditorClasses.end() )
    {
        m_urlEditorInstance = static_cast<PG_URL_EDITOR*>( it->second );
        m_urlEditorInstance->UpdateFrame( m_frame );
    }
    else
    {
        PG_URL_EDITOR* urlEditor = new PG_URL_EDITOR( m_frame );
        m_urlEditorInstance = static_cast<PG_URL_EDITOR*>( wxPropertyGrid::RegisterEditorClass( urlEditor ) );
    }

    Bind( wxEVT_MENU, &SCH_PROPERTIES_PANEL::onContextMenu, this, ID_CTX_ADD_FIELD );
    Bind( wxEVT_MENU, &SCH_PROPERTIES_PANEL::onContextMenu, this, ID_CTX_ADD_CUSTOM_PROPERTY );
    Bind( wxEVT_MENU, &SCH_PROPERTIES_PANEL::onContextMenu, this, ID_CTX_REMOVE_FIELD );
    Bind( wxEVT_MENU, &SCH_PROPERTIES_PANEL::onContextMenu, this, ID_CTX_REMOVE_CUSTOM_PROPERTY );
}


SCH_PROPERTIES_PANEL::~SCH_PROPERTIES_PANEL()
{
    m_unitEditorInstance->UpdateFrame( nullptr );
    m_fpEditorInstance->UpdateFrame( nullptr );
    m_urlEditorInstance->UpdateFrame( nullptr );
}


const SELECTION& SCH_PROPERTIES_PANEL::getSelection( SELECTION& aFallbackSelection )
{
    SCH_SELECTION_TOOL* selectionTool = m_frame->GetToolManager()->GetTool<SCH_SELECTION_TOOL>();
    const SELECTION& selection = selectionTool->GetSelection();

    if( selection.Empty() && m_frame->IsType( FRAME_SCH_SYMBOL_EDITOR ) )
    {
        SYMBOL_EDIT_FRAME* symbolFrame = static_cast<SYMBOL_EDIT_FRAME*>( m_frame );

        if( symbolFrame->GetCurSymbol() )
        {
            aFallbackSelection.Clear();
            aFallbackSelection.Add( symbolFrame->GetCurSymbol() );
            return aFallbackSelection;
        }
    }

    return selection;
}


EDA_ITEM* SCH_PROPERTIES_PANEL::getFrontItem()
{
    SELECTION fallbackSelection;
    const SELECTION& selection = getSelection( fallbackSelection );

    return selection.Empty() ? nullptr : selection.Front();
}


void SCH_PROPERTIES_PANEL::UpdateData()
{
    SELECTION fallbackSelection;
    const SELECTION& selection = getSelection( fallbackSelection );

    // Will actually just be updatePropertyValues() if selection hasn't changed
    rebuildProperties( selection );
}


void SCH_PROPERTIES_PANEL::AfterCommit()
{
    SELECTION fallbackSelection;
    const SELECTION& selection = getSelection( fallbackSelection );

    rebuildProperties( selection );
}


void SCH_PROPERTIES_PANEL::rebuildProperties( const SELECTION& aSelection )
{
    m_selContainsJunctions = false;
    m_selContainsWiresOrBuses = false;

    for( EDA_ITEM* item : aSelection )
    {
        if( item->Type() == SCH_JUNCTION_T )
        {
            m_selContainsJunctions = true;

            // Dummy property which allows concurrently-selected wires to be edited
            m_propMgr.AddProperty( new DUMMY_PROPERTY<SCH_JUNCTION, WIRE_STYLE>( _HKI( "Wire Style" ) ) )
                    .SetAvailableFunc(
                            []( INSPECTABLE* )
                            {
                                return m_selContainsWiresOrBuses;
                            } );

            // Dummy property which allows concurrently-selected wires to be edited
            m_propMgr.AddProperty( new DUMMY_PROPERTY<SCH_JUNCTION, int>( _HKI( "Line Width" ) ) )
                    .SetAvailableFunc(
                            []( INSPECTABLE* )
                            {
                                return m_selContainsWiresOrBuses;
                            } );
        }
        else if( item->IsType( { SCH_ITEM_LOCATE_WIRE_T, SCH_ITEM_LOCATE_BUS_T } ) )
        {
            m_selContainsWiresOrBuses = true;

            // Dummy property which allows concurrently-selected junctions to be edited
            m_propMgr.AddProperty( new DUMMY_PROPERTY<SCH_LINE, int>( _HKI( "Diameter" ) ) )
                    .SetAvailableFunc(
                            []( INSPECTABLE* )
                            {
                                return m_selContainsJunctions;
                            } );
        }
    }

    PROPERTIES_PANEL::rebuildProperties( aSelection );

    updatePartParamChecks( aSelection );
}


void SCH_PROPERTIES_PANEL::updatePartParamChecks( const SELECTION& aSelection )
{
    for( wxPropertyGridIterator it = m_grid->GetIterator(); !it.AtEnd(); it.Next() )
    {
        PART_PARAM_SHOW_CHECK* check = dynamic_cast<PART_PARAM_SHOW_CHECK*>( it.GetProperty() );

        if( !check )
            continue;

        bool anyShown = false;
        bool anyHidden = false;

        for( EDA_ITEM* item : aSelection )
        {
            if( item->Type() != SCH_SYMBOL_T )
                continue;

            SCH_SYMBOL*      symbol = static_cast<SCH_SYMBOL*>( item );
            const wxString   name = it.GetProperty()->GetName();
            const SCH_FIELD* field = fieldForRow( *symbol, m_propMgr.GetProperty( symbol, name ), name );

            if( !field || field->GetText().IsEmpty() )
                continue;

            ( field->IsVisible() ? anyShown : anyHidden ) = true;
        }

        PART_PARAM_SHOW_CHECK::STATE state = anyShown && anyHidden ? PART_PARAM_SHOW_CHECK::MIXED
                                             : anyShown            ? PART_PARAM_SHOW_CHECK::SHOWN
                                             : anyHidden           ? PART_PARAM_SHOW_CHECK::HIDDEN
                                                                   : PART_PARAM_SHOW_CHECK::NO_VALUE;

        if( state != check->m_ShowState )
        {
            check->m_ShowState = state;
            m_grid->RefreshProperty( it.GetProperty() );
        }
    }
}


void SCH_PROPERTIES_PANEL::onGridLeftDown( wxMouseEvent& aEvent )
{
    // HitTest() takes window coordinates and allows for scrolling itself; the box extent is
    // recorded in the same coordinates, as the grid draws in them
    const wxPoint               pos = aEvent.GetPosition();
    wxPropertyGridHitTestResult hit = m_grid->HitTest( pos );
    wxPGProperty*               pgProp = hit.GetProperty();
    PART_PARAM_SHOW_CHECK*      check = dynamic_cast<PART_PARAM_SHOW_CHECK*>( pgProp );


    if( !check || hit.GetColumn() != 0 || hit.GetSplitter() >= 0 || check->m_ShowState == PART_PARAM_SHOW_CHECK::NO_VALUE
            || pos.x < check->m_BoxLeft || pos.x > check->m_BoxRight )
    {
        aEvent.Skip();
        return;
    }

    setPartParamShown( pgProp->GetName(), check->m_ShowState != PART_PARAM_SHOW_CHECK::SHOWN );
}


void SCH_PROPERTIES_PANEL::setPartParamShown( const wxString& aName, bool aShow )
{
    SELECTION        fallbackSelection;
    const SELECTION& selection = getSelection( fallbackSelection );
    SCH_COMMIT       changes( m_frame );
    SCH_SCREEN*      screen = m_frame->GetScreen();

    for( EDA_ITEM* item : selection )
    {
        if( item->Type() != SCH_SYMBOL_T )
            continue;

        SCH_SYMBOL* symbol = static_cast<SCH_SYMBOL*>( item );
        SCH_FIELD*  field = fieldForRow( *symbol, m_propMgr.GetProperty( symbol, aName ), aName );

        if( !field || field->GetText().IsEmpty() || field->IsVisible() == aShow )
            continue;

        changes.Modify( symbol, screen, RECURSE_MODE::NO_RECURSE );
        SetPartParamFieldShown( *symbol, *field, aShow );
    }

    if( changes.Empty() )
        return;

    changes.Push( aShow ? _( "Show Field" ) : _( "Hide Field" ) );

    for( EDA_ITEM* item : selection )
        m_frame->UpdateItem( item );

    AfterCommit();
}


SCH_SYMBOL* SCH_PROPERTIES_PANEL::getSinglePinMappedSymbol()
{
    SELECTION        fallbackSelection;
    const SELECTION& selection = getSelection( fallbackSelection );

    if( selection.Size() != 1 || selection.Front()->Type() != SCH_SYMBOL_T )
        return nullptr;

    SCH_SYMBOL* symbol = static_cast<SCH_SYMBOL*>( selection.Front() );

    return symbol->HasEffectiveAssociatedFootprint() ? symbol : nullptr;
}


void SCH_PROPERTIES_PANEL::onEditPinMap()
{
    SCH_SYMBOL* symbol = getSinglePinMappedSymbol();

    if( !symbol || !m_frame->IsType( FRAME_SCH ) )
        return;

    SCH_EDIT_FRAME* editFrame = static_cast<SCH_EDIT_FRAME*>( m_frame );

    DIALOG_SYMBOL_PROPERTIES dlg( editFrame, symbol );
    dlg.SelectPinMapPage();

    // The dialog can subsequently invoke a KIWAY_PLAYER as a quasimodal frame, so it must run
    // quasimodally to keep that support working.
    int retval = dlg.ShowQuasiModal();

    if( retval == SYMBOL_PROPS_EDIT_OK )
    {
        editFrame->OnModify();
        AfterCommit();
    }
    else if( retval == SYMBOL_PROPS_WANT_SET_VARIANT_SYMBOL )
    {
        editFrame->GetToolManager()->RunAction( SCH_ACTIONS::setVariantSymbol );
    }
    else if( retval == SYMBOL_PROPS_WANT_CLEAR_VARIANT_SYMBOL )
    {
        editFrame->GetToolManager()->RunAction( SCH_ACTIONS::clearVariantSymbol );
    }
}


wxPGProperty* SCH_PROPERTIES_PANEL::createPGProperty( const PROPERTY_BASE* aProperty ) const
{
    if( const PART_PARAM_DEF* param = GetPartParamDef( aProperty ) )
    {
        wxPGProperty* prop;

        if( param->m_Choices.empty() )
        {
            prop = new PGPROPERTY_PART_PARAM_TEXT();
        }
        else
        {
            wxPGChoices choices;

            for( const wxString& choice : param->m_Choices )
                choices.Add( choice );

            prop = new PGPROPERTY_PART_PARAM_CHOICE( choices );
        }

        prop->SetLabel( wxGetTranslation( aProperty->Name() ) );
        prop->SetName( aProperty->Name() );
        prop->SetClientData( const_cast<PROPERTY_BASE*>( aProperty ) );
        prop->SetHelpString( param->m_Hint.IsEmpty()
                                     ? _( "Tick the box to show the value on the schematic." )
                                     : wxString::Format( _( "For example %s.  Tick the box to show the value "
                                                            "on the schematic." ),
                                                         param->m_Hint ) );

        if( !param->m_Hint.IsEmpty() )
            prop->SetAttribute( wxPG_ATTR_HINT, wxString::Format( _( "e.g. %s" ), param->m_Hint ) );

        return prop;
    }

    wxPGProperty* prop = nullptr;

    // A symbol's fields get a "show on schematic" checkbox; the library information listed with
    // them (link, description, keywords) is not a field
    if( aProperty->OwnerHash() == TYPE_HASH( SCH_SYMBOL ) && aProperty->TypeHash() == TYPE_HASH( wxString )
        && aProperty->Group() == _HKI( "Fields" ) && aProperty->Name() != _HKI( "Library Link" )
        && aProperty->Name() != _HKI( "Library Description" ) && aProperty->Name() != _HKI( "Keywords" ) )
    {
        // The Reference field is listed as "Designator", as EasyEDA and Altium call it.  Only the
        // label changes: the row, like the field, is still named Reference.
        const wxString label = aProperty->Name() == _HKI( "Reference" ) ? _( "Designator" )
                                                                       : wxGetTranslation( aProperty->Name() );

        prop = new PGPROPERTY_FIELD_STRING();
        prop->SetLabel( label );
        prop->SetName( aProperty->Name() );
        prop->SetHelpString( label + wxS( ".  " ) + _( "Tick the box to show the value on the schematic." ) );
        prop->SetClientData( const_cast<PROPERTY_BASE*>( aProperty ) );
    }
    else
    {
        prop = PGPropertyFactory( aProperty, m_frame );
    }

    if( auto colorProp = dynamic_cast<PGPROPERTY_COLOR4D*>( prop ) )
    {
        COLOR4D bg = m_frame->GetColorSettings()->GetColor( LAYER_SCHEMATIC_BACKGROUND );
        colorProp->SetBackgroundColor( bg );
    }

    if( aProperty->Name() == GetDefaultFieldName( FIELD_T::FOOTPRINT, UNTRANSLATED ) )
        prop->SetEditor( PG_FPID_EDITOR::BuildEditorName( m_frame ) );
    else if( aProperty->Name() == GetDefaultFieldName( FIELD_T::DATASHEET, UNTRANSLATED ) )
        prop->SetEditor( PG_URL_EDITOR::BuildEditorName( m_frame ) );

    return prop;
}


PROPERTY_BASE* SCH_PROPERTIES_PANEL::getPropertyFromEvent( const wxPropertyGridEvent& aEvent ) const
{
    EDA_ITEM* item = const_cast<SCH_PROPERTIES_PANEL*>( this )->getFrontItem();

    if( !item || !item->IsSCH_ITEM() )
        return nullptr;

    SCH_ITEM* firstItem = static_cast<SCH_ITEM*>( item );

    wxCHECK_MSG( firstItem, nullptr, wxT( "getPropertyFromEvent for a property with nothing selected!") );

    PROPERTY_BASE* property = m_propMgr.GetProperty( firstItem, aEvent.GetPropertyName() );
    wxCHECK_MSG( property, nullptr, wxT( "getPropertyFromEvent for a property not found on the selected item!" ) );

    return property;
}


void SCH_PROPERTIES_PANEL::valueChanging( wxPropertyGridEvent& aEvent )
{
    if( m_SuppressGridChangeEvents )
        return;

    EDA_ITEM* frontItem = getFrontItem();

    if( !frontItem )
        return;

    if( PROPERTY_BASE* property = getPropertyFromEvent( aEvent ) )
    {
        wxVariant newValue = aEvent.GetPropertyValue();

        if( VALIDATOR_RESULT validationFailure = property->Validate( newValue.GetAny(), frontItem ) )
        {
            wxString errorMsg = wxString::Format( wxS( "%s: %s" ), wxGetTranslation( property->Name() ),
                                                  validationFailure->get()->Format( m_frame ) );
            m_frame->ShowInfoBarError( errorMsg );
            aEvent.Veto();
            return;
        }

        aEvent.Skip();
    }
}


void SCH_PROPERTIES_PANEL::valueChanged( wxPropertyGridEvent& aEvent )
{
    if( m_SuppressGridChangeEvents )
        return;

    SELECTION fallbackSelection;
    const SELECTION& selection = getSelection( fallbackSelection );

    wxCHECK( getPropertyFromEvent( aEvent ), /* void */ );

    wxVariant   newValue = aEvent.GetPropertyValue();
    SCH_COMMIT  changes( m_frame );
    SCH_SCREEN* screen = m_frame->GetScreen();

    PROPERTY_COMMIT_HANDLER handler( &changes );

    for( EDA_ITEM* edaItem : selection )
    {
        if( !edaItem->IsSCH_ITEM() )
            continue;

        SCH_ITEM* item = static_cast<SCH_ITEM*>( edaItem );
        PROPERTY_BASE* property = m_propMgr.GetProperty( item, aEvent.GetPropertyName() );
        wxCHECK2( property, continue );

        // Editing reference text in the schematic must go through the parent symbol in order to handle
        // symbol instance data properly.
        if( item->Type() == SCH_FIELD_T && static_cast<SCH_FIELD*>( item )->GetId() == FIELD_T::REFERENCE
                && m_frame->IsType( FRAME_SCH )
                && property->Name() == wxT( "Text" ) )
        {
            SCH_SYMBOL* symbol = dynamic_cast<SCH_SYMBOL*>( item->GetParentSymbol() );
            wxCHECK2( symbol, continue );

            changes.Modify( symbol, screen, RECURSE_MODE::NO_RECURSE );
            symbol->SetRefProp( newValue.GetString() );
            symbol->SyncOtherUnits( symbol->Schematic()->CurrentSheet(), changes, property );
            continue;
        }

        // Editing field text in the schematic when a variant is active must use variant-aware
        // SetText to properly store the value as a variant override.
        if( item->Type() == SCH_FIELD_T
                && m_frame->IsType( FRAME_SCH )
                && property->Name() == wxT( "Text" ) )
        {
            SCH_FIELD* field = static_cast<SCH_FIELD*>( item );
            SCH_SYMBOL* symbol = dynamic_cast<SCH_SYMBOL*>( item->GetParentSymbol() );

            if( symbol && symbol->Schematic() )
            {
                wxString variantName = symbol->Schematic()->GetCurrentVariant();

                if( !variantName.IsEmpty() )
                {
                    changes.Modify( symbol, screen, RECURSE_MODE::NO_RECURSE );
                    field->SetText( newValue.GetString(), &symbol->Schematic()->CurrentSheet(), variantName );
                    symbol->SyncOtherUnits( symbol->Schematic()->CurrentSheet(), changes, nullptr, variantName );
                    continue;
                }
            }
        }

        // Changing a sheet's filename field requires file operations to match the dialog behavior.
        if( item->Type() == SCH_FIELD_T
                && m_frame->IsType( FRAME_SCH )
                && property->Name() == wxT( "Text" ) )
        {
            SCH_FIELD* field = static_cast<SCH_FIELD*>( item );
            SCH_SHEET* sheet = dynamic_cast<SCH_SHEET*>( item->GetParent() );

            if( sheet && field->GetId() == FIELD_T::SHEET_FILENAME )
            {
                SCH_EDIT_FRAME* editFrame = static_cast<SCH_EDIT_FRAME*>( m_frame );

                if( !handleSheetFilenameChange( editFrame, sheet, changes, newValue.GetString() ) )
                {
                    UpdateData();
                    return;
                }

                continue;
            }
        }

        if( item->Type() == SCH_TABLECELL_T )
            changes.Modify( item->GetParent(), screen, RECURSE_MODE::NO_RECURSE );
        else
            changes.Modify( item, screen, RECURSE_MODE::NO_RECURSE );

        item->Set( property, newValue );

        if( SCH_SYMBOL* symbol = dynamic_cast<SCH_SYMBOL*>( item ) )
        {
            symbol->SyncOtherUnits( symbol->Schematic()->CurrentSheet(), changes, property,
                                    symbol->Schematic()->GetCurrentVariant() );
        }
    }

    changes.Push( _( "Edit Properties" ) );

    // Force a repaint of the items whose properties were changed
    // This is necessary to update field displays in the schematic view
    for( EDA_ITEM* edaItem : selection )
        m_frame->UpdateItem( edaItem );

    // Perform grid updates as necessary based on value change
    AfterCommit();

    aEvent.Skip();
}


bool SCH_PROPERTIES_PANEL::handleSheetFilenameChange( SCH_EDIT_FRAME* aFrame, SCH_SHEET* aSheet,
                                                       SCH_COMMIT& aChanges,
                                                       const wxString& aNewFilename )
{
    wxString newFilename = EnsureFileExtension( aNewFilename, FILEEXT::KiCadSchematicFileExtension );

    if( newFilename.IsEmpty() || !IsFullFileNameValid( newFilename ) )
    {
        DisplayError( aFrame, _( "A sheet must have a valid file name." ) );
        return false;
    }

    // Normalize separators to unix notation
    newFilename.Replace( wxT( "\\" ), wxT( "/" ) );

    wxString oldFilename = aSheet->GetFileName();
    oldFilename.Replace( wxT( "\\" ), wxT( "/" ) );

    if( newFilename == oldFilename )
        return true;

    if( !aFrame->ChangeSheetFile( aSheet, newFilename ) )
        return false;

    SCH_SCREEN* currentScreen = aFrame->GetCurrentSheet().LastScreen();
    aChanges.Modify( aSheet, currentScreen, RECURSE_MODE::NO_RECURSE );
    aSheet->SetFileName( newFilename );

    return true;
}


bool SCH_PROPERTIES_PANEL::isKeyEditable( const wxPGProperty* aPGProp ) const
{
    PROPERTY_BASE* prop = static_cast<PROPERTY_BASE*>( aPGProp->GetClientData() );

    if( !prop )
        return false;

    EDA_ITEM* item = const_cast<SCH_PROPERTIES_PANEL*>( this )->getFrontItem();

    if( !item )
        return false;

    if( prop->Group() == _HKI( "Custom Properties" ) )
        return true;

    // Part parameters are named by their schema
    if( prop->Group() == PART_PARAMS_GROUP )
        return false;

    if( item->Type() == SCH_SYMBOL_T )
    {
        SCH_FIELD* field = static_cast<SCH_SYMBOL*>( item )->GetField( prop->Name() );
        return field && !field->IsMandatory();
    }
    else if( item->Type() == SCH_SHEET_T )
    {
        SCH_FIELD* field = static_cast<SCH_SHEET*>( item )->GetField( prop->Name() );
        return field && !field->IsMandatory();
    }

    return false;
}


bool SCH_PROPERTIES_PANEL::isKeyNameInUse( const wxString& aName ) const
{
    EDA_ITEM* item = const_cast<SCH_PROPERTIES_PANEL*>( this )->getFrontItem();

    if( !item )
        return false;

    return m_propMgr.GetProperty( item, aName ) != nullptr;
}


void SCH_PROPERTIES_PANEL::onKeyRenamed( const wxString& aOldName, const wxString& aNewName )
{
    SELECTION fallbackSelection;
    const SELECTION& selection = getSelection( fallbackSelection );

    SCH_COMMIT  changes( m_frame );
    SCH_SCREEN* screen = m_frame->GetScreen();
    PROPERTY_COMMIT_HANDLER handler( &changes );

    for( EDA_ITEM* edaItem : selection )
    {
        if( !edaItem->IsSCH_ITEM() )
            continue;

        SCH_ITEM* item = static_cast<SCH_ITEM*>( edaItem );
        bool      renamed = false;

        if( item->Type() == SCH_SYMBOL_T )
        {
            SCH_SYMBOL* symbol = static_cast<SCH_SYMBOL*>( item );
            SCH_FIELD*  field  = symbol->GetField( aOldName );

            if( field && !field->IsMandatory() )
            {
                changes.Modify( symbol, screen, RECURSE_MODE::NO_RECURSE );
                field->SetName( aNewName );
                renamed = true;
            }
        }
        else if( item->Type() == SCH_SHEET_T )
        {
            SCH_SHEET* sheet = static_cast<SCH_SHEET*>( item );
            SCH_FIELD* field = sheet->GetField( aOldName );

            if( field && !field->IsMandatory() )
            {
                changes.Modify( sheet, screen, RECURSE_MODE::NO_RECURSE );
                field->SetName( aNewName );
                renamed = true;
            }
        }

        if( !renamed )
        {
            if( wxString value; item->GetCustomProperty( aOldName, value ) )
            {
                changes.Modify( item, screen, RECURSE_MODE::NO_RECURSE );
                item->RemoveCustomProperty( aOldName );
                item->SetCustomProperty( aNewName, value );
            }
        }
    }

    changes.Push( _( "Rename Property" ) );

    AfterCommit();
}


bool SCH_PROPERTIES_PANEL::buildContextMenu( wxMenu& aMenu, wxPGProperty* aPGProp )
{
    if( aPGProp->IsCategory() )
    {
        if( aPGProp->GetLabel() == wxGetTranslation( _HKI( "Fields" ) ) )
            aMenu.Append( ID_CTX_ADD_FIELD, _( "Add Field" ) );
        else if( aPGProp->GetLabel() == wxGetTranslation( _HKI( "Custom Properties" ) ) )
            aMenu.Append( ID_CTX_ADD_CUSTOM_PROPERTY, _( "Add Custom Property" ) );
    }
    else
    {
        PROPERTY_BASE* prop = static_cast<PROPERTY_BASE*>( aPGProp->GetClientData() );

        if( !prop )
            return false;

        if( prop->Group() == _HKI( "Fields" ) )
        {
            if( isKeyEditable( aPGProp ) )
                aMenu.Append( ID_CTX_REMOVE_FIELD, _( "Remove Field" ) );

            aMenu.Append( ID_CTX_ADD_FIELD, _( "Add Field" ) );
        }
        else if( prop->Group() == _HKI( "Custom Properties" ) )
        {
            aMenu.Append( ID_CTX_REMOVE_CUSTOM_PROPERTY, _( "Remove Custom Property" ) );
            aMenu.Append( ID_CTX_ADD_CUSTOM_PROPERTY, _( "Add Custom Property" ) );
        }
    }

    return aMenu.GetMenuItemCount() > 0;
}


void SCH_PROPERTIES_PANEL::onContextMenu( wxCommandEvent& aEvent )
{
    switch( aEvent.GetId() )
    {
    case ID_CTX_ADD_FIELD:             addBlankField();                           break;
    case ID_CTX_ADD_CUSTOM_PROPERTY:   addBlankCustomProperty();                 break;
    case ID_CTX_REMOVE_FIELD:          removeField( m_contextMenuPropertyName ); break;
    case ID_CTX_REMOVE_CUSTOM_PROPERTY: removeCustomProperty( m_contextMenuPropertyName ); break;
    default:                                                                     break;
    }
}


void SCH_PROPERTIES_PANEL::addBlankField()
{
    SELECTION fallbackSelection;
    const SELECTION& selection = getSelection( fallbackSelection );

    settlePendingLabelEdit();

    if( selection.Empty() )
        return;

    wxString name;

    for( int n = 0; ; ++n )
    {
        name   = GetUserFieldName( n, UNTRANSLATED );
        bool used = false;

        for( EDA_ITEM* item : selection )
        {
            if( item->Type() == SCH_SYMBOL_T && static_cast<SCH_SYMBOL*>( item )->GetField( name ) )
                used = true;
            else if( item->Type() == SCH_SHEET_T && static_cast<SCH_SHEET*>( item )->GetField( name ) )
                used = true;
        }

        if( !used )
            break;
    }

    SCH_COMMIT  changes( m_frame );
    SCH_SCREEN* screen = m_frame->GetScreen();
    PROPERTY_COMMIT_HANDLER handler( &changes );

    for( EDA_ITEM* edaItem : selection )
    {
        if( !edaItem->IsSCH_ITEM() )
            continue;

        SCH_ITEM* item = static_cast<SCH_ITEM*>( edaItem );

        if( item->Type() == SCH_SYMBOL_T )
        {
            SCH_SYMBOL* symbol   = static_cast<SCH_SYMBOL*>( item );
            SCH_FIELD*  newField = symbol->AddField( SCH_FIELD( symbol, FIELD_T::USER, name ) );

            newField->SetVisible( false );
            changes.Modify( symbol, screen, RECURSE_MODE::NO_RECURSE );
        }
        else if( item->Type() == SCH_SHEET_T )
        {
            SCH_SHEET* sheet    = static_cast<SCH_SHEET*>( item );
            SCH_FIELD* newField = sheet->AddField( SCH_FIELD( sheet, FIELD_T::SHEET_USER, name ) );

            newField->SetVisible( false );
            changes.Modify( sheet, screen, RECURSE_MODE::NO_RECURSE );
        }
    }

    changes.Push( _( "Add Field" ) );
    AfterCommit();

    m_pendingNewKey = name;

    beginLabelEdit( name, true );
}


void SCH_PROPERTIES_PANEL::addBlankCustomProperty()
{
    SELECTION fallbackSelection;
    const SELECTION& selection = getSelection( fallbackSelection );

    settlePendingLabelEdit();

    if( selection.Empty() )
        return;

    wxString name;

    for( int n = 0; ; ++n )
    {
        name   = wxString::Format( wxS( "Property%d" ), n );
        bool used = false;

        for( EDA_ITEM* item : selection )
        {
            if( wxString dummy; item->GetCustomProperty( name, dummy ) )
            {
                used = true;
                break;
            }
        }

        if( !used )
            break;
    }

    SCH_COMMIT  changes( m_frame );
    SCH_SCREEN* screen = m_frame->GetScreen();
    PROPERTY_COMMIT_HANDLER handler( &changes );

    for( EDA_ITEM* edaItem : selection )
    {
        if( !edaItem->IsSCH_ITEM() )
            continue;

        SCH_ITEM* item = static_cast<SCH_ITEM*>( edaItem );

        changes.Modify( item, screen, RECURSE_MODE::NO_RECURSE );
        item->SetCustomProperty( name, wxEmptyString );
    }

    changes.Push( _( "Add Custom Property" ) );
    AfterCommit();

    m_pendingNewKey = name;

    beginLabelEdit( name, true );
}


void SCH_PROPERTIES_PANEL::removeField( const wxString& aName )
{
    SELECTION fallbackSelection;
    const SELECTION& selection = getSelection( fallbackSelection );

    SCH_COMMIT  changes( m_frame );
    SCH_SCREEN* screen = m_frame->GetScreen();
    PROPERTY_COMMIT_HANDLER handler( &changes );

    for( EDA_ITEM* edaItem : selection )
    {
        if( !edaItem->IsSCH_ITEM() )
            continue;

        SCH_ITEM* item = static_cast<SCH_ITEM*>( edaItem );

        if( item->Type() == SCH_SYMBOL_T )
        {
            SCH_SYMBOL* symbol = static_cast<SCH_SYMBOL*>( item );
            SCH_FIELD*  field  = symbol->GetField( aName );

            if( field && !field->IsMandatory() )
            {
                changes.Modify( symbol, screen, RECURSE_MODE::NO_RECURSE );
                symbol->RemoveField( aName );
            }
        }
        else if( item->Type() == SCH_SHEET_T )
        {
            SCH_SHEET* sheet = static_cast<SCH_SHEET*>( item );
            auto&      fields = sheet->GetFields();

            for( auto it = fields.begin(); it != fields.end(); ++it )
            {
                if( !it->IsMandatory() && it->GetName() == aName )
                {
                    changes.Modify( sheet, screen, RECURSE_MODE::NO_RECURSE );
                    fields.erase( it );
                    break;
                }
            }
        }
    }

    changes.Push( _( "Remove Field" ) );
    AfterCommit();
}


void SCH_PROPERTIES_PANEL::removeCustomProperty( const wxString& aName )
{
    SELECTION fallbackSelection;
    const SELECTION& selection = getSelection( fallbackSelection );

    SCH_COMMIT  changes( m_frame );
    SCH_SCREEN* screen = m_frame->GetScreen();
    PROPERTY_COMMIT_HANDLER handler( &changes );

    for( EDA_ITEM* edaItem : selection )
    {
        if( !edaItem->IsSCH_ITEM() )
            continue;

        SCH_ITEM* item = static_cast<SCH_ITEM*>( edaItem );

        changes.Modify( item, screen, RECURSE_MODE::NO_RECURSE );
        item->RemoveCustomProperty( aName );
    }

    changes.Push( _( "Remove Custom Property" ) );
    AfterCommit();
}


void SCH_PROPERTIES_PANEL::onNewItemLeftBlank( const wxString& aKey )
{
    // Note: currently assuming that any newly-created item from the panel is either a field or
    // a custom property because those are the types we currently support.
    if( EDA_ITEM* item = getFrontItem() )
    {
        if( item->Type() == SCH_SYMBOL_T && static_cast<SCH_SYMBOL*>( item )->GetField( aKey ) )
            removeField( aKey );
        else if( item->Type() == SCH_SHEET_T && static_cast<SCH_SHEET*>( item )->GetField( aKey ) )
            removeField( aKey );
        else
            removeCustomProperty( aKey );
    }
}


void SCH_PROPERTIES_PANEL::OnLanguageChanged( wxCommandEvent& aEvent )
{
    PROPERTIES_PANEL::OnLanguageChanged( aEvent );

    aEvent.Skip();
}


bool SCH_PROPERTIES_PANEL::getItemValue( EDA_ITEM* aItem, PROPERTY_BASE* aProperty, wxVariant& aValue )
{
    // For SCH_FIELD "Text" property, return the variant-aware value when a variant is active
    if( aItem->Type() == SCH_FIELD_T
            && m_frame->IsType( FRAME_SCH )
            && aProperty->Name() == wxT( "Text" ) )
    {
        SCH_FIELD* field = static_cast<SCH_FIELD*>( aItem );
        SCH_SYMBOL* symbol = dynamic_cast<SCH_SYMBOL*>( field->GetParentSymbol() );

        if( symbol && symbol->Schematic() )
        {
            wxString variantName = symbol->Schematic()->GetCurrentVariant();

            if( !variantName.IsEmpty() )
            {
                wxString text = field->GetText( &symbol->Schematic()->CurrentSheet(), variantName );
                aValue = wxVariant( text );
                return true;
            }
        }
    }

    return PROPERTIES_PANEL::getItemValue( aItem, aProperty, aValue );
}
