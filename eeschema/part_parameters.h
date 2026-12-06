/*
 * This program source code file is part of KiCad, a free EDA CAD application.
 *
 * Copyright The KiCad Developers, see AUTHORS.txt for contributors.
 *
 * This program is free software; you can redistribute it and/or modify it
 * under the terms of the GNU General Public License as published by the
 * Free Software Foundation; either version 3 of the License, or (at your
 * option) any later version.
 *
 * This program is distributed in the hope that it will be useful, but
 * WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
 * General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program.  If not, see <https://www.gnu.org/licenses/>.
 */

#ifndef PART_PARAMETERS_H
#define PART_PARAMETERS_H

#include <memory>
#include <vector>

#include <wx/string.h>

class PROPERTY_BASE;
class SCH_FIELD;
class SCH_SYMBOL;

/**
 * Part parameters: the electrical ratings of a part (a capacitor's voltage rating and dielectric,
 * an inductor's saturation current and DCR, a resistor's tolerance and power rating, ...).
 *
 * Each parameter is stored as an ordinary symbol field, hidden by default, so that it shows up in
 * BOMs and the fields table and survives in stock KiCad.  What this adds is a schema: which
 * parameters a part has, inferred from its reference designator, with suggested values, so the
 * properties panel can list them in a "Part Parameters" group, including the ones not filled in.
 */

/// The properties panel group the parameters are listed in
#define PART_PARAMS_GROUP _HKI( "Part Parameters" )

struct PART_PARAM_DEF
{
    /// The field the value is stored in
    wxString              m_Name;

    /// Other field names the same parameter is commonly stored under; an existing field with one of
    /// these names is shown and edited in place of creating m_Name
    std::vector<wxString> m_Aliases;

    /// Suggested values, offered in a drop-down; any other text can still be typed
    std::vector<wxString> m_Choices;

    /// Example value shown while the parameter is empty
    wxString              m_Hint;

    /// When set, the parameter only applies once the m_DependsOn parameter's value contains one of
    /// m_WhenAnyOf (case-insensitive), e.g. "Dielectric" once "Capacitor Type" is an MLCC.
    wxString              m_DependsOn;
    std::vector<wxString> m_WhenAnyOf;

    /// Inverts the condition: the parameter applies unless m_DependsOn contains one of m_WhenAnyOf
    /// (a package's supply current, except on amplifiers, which list it per amplifier)
    bool                  m_Unless = false;
};


struct PART_CLASS_DEF
{
    wxString                    m_Name;
    std::vector<PART_PARAM_DEF> m_Params;
};


/**
 * @return the kind of part \a aSymbol is (capacitor, resistor, ...), from its reference designator
 *         prefix, or nullptr for parts without parameters (power symbols, test points, ...).
 */
const PART_CLASS_DEF* ClassifyPart( const SCH_SYMBOL& aSymbol );

/// @return the part type named \a aName ("Capacitor", "IC", ...), or nullptr
const PART_CLASS_DEF* FindPartClass( const wxString& aName );

/**
 * @return the first parameter definition named \a aName in any part type, or nullptr.  Used to
 *         find the fields a parameter may already be stored under (its aliases).
 */
const PART_PARAM_DEF* FindPartParamDef( const wxString& aName );

/**
 * @return the parameters of \a aClass that apply to \a aSymbol: the unconditional ones, the
 *         conditional ones whose condition holds, and any others that already have a value.
 */
std::vector<const PART_PARAM_DEF*> ApplicablePartParams( const SCH_SYMBOL& aSymbol, const PART_CLASS_DEF& aClass );

/**
 * @return the field holding \a aParam on \a aSymbol, under its name or one of its aliases, or
 *         nullptr when the symbol has no such field.
 */
SCH_FIELD*       FindPartParamField( SCH_SYMBOL& aSymbol, const PART_PARAM_DEF& aParam );
const SCH_FIELD* FindPartParamField( const SCH_SYMBOL& aSymbol, const PART_PARAM_DEF& aParam );

/**
 * @return true when a field named \a aFieldName holds one of \a aClass's parameters, so it is listed
 *         with the part parameters rather than with the other fields.
 */
bool IsPartParamFieldName( const PART_CLASS_DEF& aClass, const wxString& aFieldName );

/**
 * Show or hide a parameter field on the schematic.  A field being shown that has never been placed
 * or that would overlap another visible field is moved below the symbol's lowest visible field.
 */
void SetPartParamFieldShown( SCH_SYMBOL& aSymbol, SCH_FIELD& aField, bool aShow );

/**
 * @return a new properties panel entry for parameter \a aParam of a symbol.  Its value is the
 *         field's text; setting it creates the field (hidden) or, with an empty string, removes it.
 */
std::unique_ptr<PROPERTY_BASE> CreatePartParamProperty( const PART_PARAM_DEF& aParam );

/// @return a new read-only properties panel entry naming the part's type (Capacitor, ...)
std::unique_ptr<PROPERTY_BASE> CreatePartTypeProperty();

/// @return the definition behind \a aProperty, or nullptr when it is not a part parameter property
const PART_PARAM_DEF* GetPartParamDef( const PROPERTY_BASE* aProperty );

/// @return the name of the read-only row naming the part's type
const wxString& PartTypePropertyName();

#endif // PART_PARAMETERS_H
