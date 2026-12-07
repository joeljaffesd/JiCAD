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

#ifndef LCSC_PART_PARAMS_H
#define LCSC_PART_PARAMS_H

#include <utility>
#include <vector>

#include <wx/string.h>

class LIB_SYMBOL;
class SCH_SYMBOL;

/**
 * Part parameters (see part_parameters.h) filled in from LCSC's product data.
 *
 * LCSC lists every part's specifications under its own names ("Power(Watts)", "Temperature
 * Coefficient", "Current - Saturation(Isat)", ...); these are translated to the parameter schema's
 * field names, and the type parameters (Capacitor Type, Diode Type, Transistor Type, ...) are worked
 * out from the part's category and description.
 *
 * The same translation is replayed headlessly by the JiCAD skill's jlc_import.py: keep the two in
 * step.
 */

using PART_PARAM_VALUES = std::vector<std::pair<wxString, wxString>>;

/**
 * Fetch LCSC part \a aPartNumber's parameters, as field names and values in schema order.
 * LCSC's answers, "no such part" included, are cached for the session, so asking again costs
 * nothing.
 *
 * Values LCSC does not list (an ADC's input range, an op amp's minimum load, ...) are read off the
 * datasheet by the JiCAD skill and recorded in <KiCad user settings>/jicad_part_params.json, keyed
 * by part number ({"C37593": {"Input Range": "...", ...}}).  They are merged in here, and win over
 * LCSC's value for the same field.
 *
 * @return false with \a aError set when LCSC could not be reached or has no such part, and
 *         nothing is recorded for it.
 */
bool FetchLcscPartParams( const wxString& aPartNumber, PART_PARAM_VALUES& aValues, wxString& aError );

/**
 * Write the parameters of the LCSC part \a aPartNumber into \a aSymbol as hidden fields, replacing
 * any values already there.
 *
 * @return false with \a aError set when the parameters could not be fetched.
 */
bool ApplyLcscPartParams( LIB_SYMBOL& aSymbol, const wxString& aPartNumber, wxString& aError );

/**
 * Fill in the parameters \a aSymbol is missing when it carries an LCSC part number (in an LCSC or
 * supplier part field).  Values already present are kept.  Does nothing, without contacting LCSC,
 * when the symbol has no part number or already has its parameters.
 *
 * @return true when fields were added.
 */
bool FillMissingLcscPartParams( SCH_SYMBOL& aSymbol );

#endif // LCSC_PART_PARAMS_H
