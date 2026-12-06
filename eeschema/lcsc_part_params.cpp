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

#include "lcsc_part_params.h"

#include <jlc_part_import.h>
#include <json_common.h>
#include <kicad_curl/kicad_curl_easy.h>
#include <lib_symbol.h>
#include <part_parameters.h>
#include <paths.h>
#include <sch_field.h>
#include <sch_symbol.h>

#include <fmt/format.h>
#include <wx/filename.h>
#include <wx/intl.h>
#include <wx/log.h>
#include <wx/regex.h>

#include <algorithm>
#include <cstring>
#include <fstream>
#include <map>


static const wxString LCSC_DETAIL_URL = wxS( "https://wmsc.lcsc.com/ftps/wm/product/detail?productCode=%s" );

static const char* LCSC_USER_AGENT = "Mozilla/5.0 (Windows NT 10.0; Win64; x64) AppleWebKit/537.36 "
                                     "(KHTML, like Gecko) Chrome/126.0 Safari/537.36";


namespace
{

/// LCSC parameter name (compared case-insensitively) to schema parameter, for one part type
struct LCSC_PARAM_MAP
{
    const char* m_Class;      ///< schema part type, or "*" for every type
    const char* m_LcscName;
    const char* m_Field;
};


// clang-format off
const LCSC_PARAM_MAP LCSC_PARAM_MAPS[] = {
    { "*",                   "Operating Temperature",                     "Operating Temperature" },
    { "*",                   "Operating Junction Temperature Range",      "Operating Temperature" },

    { "Resistor",            "Tolerance",                                 "Tolerance" },
    { "Resistor",            "Power(Watts)",                              "Power Rating" },
    { "Resistor",            "Voltage Rating",                            "Voltage Rating" },
    { "Resistor",            "Temperature Coefficient",                   "Temperature Coefficient" },

    { "Capacitor",           "Voltage Rating",                            "Voltage Rating" },
    { "Capacitor",           "Tolerance",                                 "Tolerance" },
    { "Capacitor",           "Temperature Coefficient",                   "Dielectric" },
    { "Capacitor",           "Dielectric",                                "Dielectric" },
    { "Capacitor",           "Equivalent Series Resistance(ESR)",         "ESR" },
    { "Capacitor",           "Ripple Current",                            "Ripple Current" },
    { "Capacitor",           "Lifetime",                                  "Lifetime" },
    { "Capacitor",           "Leakage Current",                           "Leakage Current" },

    { "Inductor",            "Tolerance",                                 "Tolerance" },
    { "Inductor",            "Current Rating",                            "Current Rating" },
    { "Inductor",            "Current - Saturation(Isat)",                "Saturation Current" },
    { "Inductor",            "DC Resistance(DCR)",                        "DCR" },
    { "Inductor",            "Frequency - Self Resonant",                 "SRF" },
    { "Inductor",            "Shielding",                                 "Shielding" },

    { "Ferrite Bead",        "Impedance @ Frequency",                     "Impedance" },
    { "Ferrite Bead",        "Tolerance",                                 "Tolerance" },
    { "Ferrite Bead",        "Current Rating",                            "Current Rating" },
    { "Ferrite Bead",        "DC Resistance(DCR)",                        "DCR" },

    { "Diode",               "Voltage - DC Reverse (Vr) (Max)",           "Reverse Voltage" },
    { "Diode",               "Current - Rectified",                       "Forward Current" },
    { "Diode",               "Voltage - Forward(Vf@If)",                  "Forward Voltage" },
    { "Diode",               "Non-Repetitive Peak Forward Surge Current", "Surge Current" },
    { "Diode",               "Reverse Recovery Time (trr)",               "Reverse Recovery Time" },
    { "Diode",               "Zener Voltage(Nom)",                        "Zener Voltage" },
    { "Diode",               "Tolerance",                                 "Tolerance" },
    { "Diode",               "Impedance(Zzt)",                            "Zener Impedance" },
    { "Diode",               "Pd - Power Dissipation",                    "Power Rating" },
    { "Diode",               "Reverse Leakage Current (Ir)",              "Reverse Leakage" },
    { "Diode",               "Reverse Stand-Off Voltage (Vrwm)",          "Standoff Voltage" },
    { "Diode",               "Voltage - Breakdown",                       "Breakdown Voltage" },
    { "Diode",               "Breakdown Voltage",                         "Breakdown Voltage" },
    { "Diode",               "Clamping Voltage",                          "Clamping Voltage" },
    { "Diode",               "Peak Pulse Power Dissipation (Ppp)",        "Peak Pulse Power" },
    { "Diode",               "Peak Pulse Current (Ipp)",                  "Peak Pulse Current" },
    { "Diode",               "Junction Capacitance",                      "Capacitance" },
    { "Diode",               "Capacitance",                               "Capacitance" },
    { "Diode",               "Polarity",                                  "Directionality" },

    { "LED",                 "Illumination Color",                        "Color" },
    { "LED",                 "Voltage - Forward(Vf)",                     "Forward Voltage" },
    { "LED",                 "Forward Current",                           "Forward Current" },
    { "LED",                 "Wavelength",                                "Wavelength" },
    { "LED",                 "Luminous Intensity",                        "Luminous Intensity" },
    { "LED",                 "Viewing Angle",                             "Viewing Angle" },

    { "Transistor",          "Collector - Emitter Voltage VCEO",          "Vceo" },
    { "Transistor",          "Current - Collector(Ic)",                   "Ic Max" },
    { "Transistor",          "DC Current Gain",                           "hFE" },
    { "Transistor",          "Collector - Base Voltage VCBO",             "Vcbo" },
    { "Transistor",          "Emitter-Base Voltage VEBO",                 "Vebo" },
    { "Transistor",          "Transition frequency(fT)",                  "fT" },
    { "Transistor",          "Vce Saturation(VCE(sat))",                  "Vce(sat)" },
    { "Transistor",          "Drain to Source Voltage",                   "Vds Max" },
    { "Transistor",          "Vgs",                                       "Vgs Max" },
    { "Transistor",          "Current - Continuous Drain(Id)",            "Id Max" },
    { "Transistor",          "RDS(on)",                                   "Rds(on)" },
    { "Transistor",          "Gate Threshold Voltage (Vgs(th))",          "Vgs(th)" },
    { "Transistor",          "Gate Charge(Qg)",                           "Gate Charge" },
    { "Transistor",          "Ciss-Input Capacitance",                    "Input Capacitance" },
    { "Transistor",          "Pd - Power Dissipation",                    "Power Rating" },

    { "Crystal / Oscillator","Frequency Tolerance",                       "Frequency Tolerance" },
    { "Crystal / Oscillator","Normal temperature Frequency Tolerance",    "Frequency Tolerance" },
    { "Crystal / Oscillator","Frequency Stability",                       "Frequency Stability" },
    { "Crystal / Oscillator","Load Capacitance",                          "Load Capacitance" },
    { "Crystal / Oscillator","Equivalent Series Resistance(ESR)",         "ESR" },
    { "Crystal / Oscillator","Voltage - Supply",                          "Supply Voltage" },
    { "Crystal / Oscillator","Output Type",                               "Output Type" },

    { "Fuse",                "Current Rating",                            "Current Rating" },
    { "Fuse",                "Hold Current",                              "Hold Current" },
    { "Fuse",                "Trip Current",                              "Trip Current" },
    { "Fuse",                "Voltage - Max",                             "Voltage Rating" },
    { "Fuse",                "Voltage Rating",                            "Voltage Rating" },
    { "Fuse",                "Breaking Capacity",                         "Breaking Capacity" },

    { "Connector",           "Pitch",                                     "Pitch" },
    { "Connector",           "Current Rating",                            "Current Rating" },
    { "Connector",           "Voltage Rating",                            "Voltage Rating" },

    { "Switch",              "Circuit",                                   "Contact Form" },
    { "Switch",              "Contact Current",                           "Current Rating" },
    { "Switch",              "Current Rating",                            "Current Rating" },
    { "Switch",              "Voltage Rating",                            "Voltage Rating" },
    { "Switch",              "Operating Force",                           "Actuation Force" },

    { "Relay",               "Coil Voltage",                              "Coil Voltage" },
    { "Relay",               "Coil Resistance",                           "Coil Resistance" },
    { "Relay",               "Contact Form",                              "Contact Form" },
    { "Relay",               "Contact Rating",                            "Contact Current" },
    { "Relay",               "Contact Current",                           "Contact Current" },

    { "Battery",             "Nominal Voltage",                           "Nominal Voltage" },
    { "Battery",             "Capacity",                                  "Capacity" },

    { "IC",                  "Voltage - Supply",                          "Supply Voltage" },
    { "IC",                  "Single Supply",                             "Supply Voltage" },
    { "IC",                  "Operating Voltage",                         "Supply Voltage" },
    { "IC",                  "Dual Supply",                               "Dual Supply Voltage" },
    { "IC",                  "Current - Supply",                          "Supply Current" },
    { "IC",                  "Supply Current (Iq)",                       "Supply Current" },
    { "IC",                  "Quiescent Current",                         "Supply Current" },
    { "IC",                  "Quiescent Current(Iq)",                     "Supply Current" },
    { "IC",                  "Quiescent Current (Iq)",                    "Supply Current" },
    { "IC",                  "Quiescent Supply Current",                  "Supply Current" },
    { "IC",                  "Supply Current",                            "Supply Current" },
    { "IC",                  "Standby Supply Current",                    "Standby Current" },
    { "IC",                  "Number of Channels",                        "Channels" },
    { "IC",                  "Speaker Channels",                          "Channels" },
    { "IC",                  "Gain Bandwidth Product",                    "Gain Bandwidth Product" },
    { "IC",                  "Slew Rate",                                 "Slew Rate" },
    { "IC",                  "Vos - Input Offset Voltage",                "Input Offset Voltage" },
    { "IC",                  "Ib - Input Bias Current",                   "Input Bias Current" },
    { "IC",                  "Input Voltage Noise Density",               "Input Voltage Noise" },
    { "IC",                  "Common Mode Rejection Ratio(CMRR)",         "CMRR" },
    { "IC",                  "Rail to Rail",                              "Rail-to-Rail" },
    { "IC",                  "Output Current",                            "Output Current" },
    { "IC",                  "Propagation Delay(tpd)",                    "Propagation Delay" },
    { "IC",                  "Propagation Delay",                         "Propagation Delay" },
    { "IC",                  "Output Type",                               "Output Type" },
    { "IC",                  "Resolution(Bits)",                          "Resolution" },
    { "IC",                  "Resolution (Bits)",                         "Resolution" },
    { "IC",                  "Sampling Rate",                             "Sample Rate" },
    { "IC",                  "ADC architecture",                          "Architecture" },
    { "IC",                  "Settling Time",                             "Settling Time" },
    { "IC",                  "Voltage Reference",                         "Vref" },
    { "IC",                  "Integral non - linearity",                  "INL" },
    { "IC",                  "S/N Ratio",                                 "SNR" },
    { "IC",                  "Signal-to-Noise Ratio",                     "SNR" },
    { "IC",                  "Total Harmonic Distortion + Noise (THD+N)", "THD+N" },
    { "IC",                  "Interface",                                 "Interface" },
    { "IC",                  "Interface Type",                            "Interface" },
    { "IC",                  "Output Power",                              "Output Power" },
    { "IC",                  "Class",                                     "Amplifier Class" },
    { "IC",                  "Output Voltage",                            "Output Voltage" },
    { "IC",                  "Dropout Voltage",                           "Dropout Voltage" },
    { "IC",                  "Power Supply Rejection Ratio (PSRR)",       "PSRR" },
    { "IC",                  "Topology",                                  "Topology" },
    { "IC",                  "Frequency - Switching",                     "Switching Frequency" },
    { "IC",                  "Tolerance",                                 "Initial Accuracy" },
    { "IC",                  "Temperature Coefficient",                   "Temperature Coefficient" },
    { "IC",                  "CPU Core",                                  "Core" },
    { "IC",                  "CPU Maximum Speed",                         "Clock Speed" },
    { "IC",                  "Program Storage Size",                      "Flash" },
    { "IC",                  "RAM Size",                                  "RAM" },
    { "IC",                  "Number of I/O",                             "I/O Count" },
    { "IC",                  "ADC (Bit)",                                 "ADC" },
    { "IC",                  "Memory Size",                               "Memory Size" },
    { "IC",                  "Data Rate",                                 "Data Rate" },
    { "IC",                  "Clock Frequency",                           "Data Rate" },
};
// clang-format on


bool contains( const wxString& aHaystack, const wxString& aNeedle )
{
    return aHaystack.Lower().Contains( aNeedle.Lower() );
}


/**
 * @return the schema part type LCSC's category puts a part in.  The category, not the reference
 *         designator, decides which LCSC parameters mean what.
 */
wxString partClassOf( const wxString& aParentCatalog, const wxString& aCatalog )
{
    static const wxRegEx led( wxS( "(^|[^A-Za-z])LED([^A-Za-z]|$)" ) );

    if( contains( aCatalog, wxS( "ferrite" ) ) || contains( aCatalog, wxS( "bead" ) ) )
        return wxS( "Ferrite Bead" );

    if( contains( aParentCatalog, wxS( "crystal" ) ) )
        return wxS( "Crystal / Oscillator" );

    if( contains( aCatalog, wxS( "fuse" ) ) )
        return wxS( "Fuse" );

    if( led.Matches( aCatalog ) )
        return wxS( "LED" );

    for( const wxString& keyword : { wxS( "diode" ), wxS( "rectifier" ), wxS( "tvs" ), wxS( "esd" ), wxS( "zener" ) } )
    {
        if( contains( aCatalog, keyword ) )
            return wxS( "Diode" );
    }

    if( contains( aCatalog, wxS( "resistor" ) ) || contains( aCatalog, wxS( "potentiometer" ) )
        || contains( aParentCatalog, wxS( "resistor" ) ) )
        return wxS( "Resistor" );

    if( contains( aCatalog, wxS( "capacitor" ) ) || contains( aParentCatalog, wxS( "capacitor" ) ) )
        return wxS( "Capacitor" );

    if( contains( aCatalog, wxS( "inductor" ) ) || contains( aParentCatalog, wxS( "inductor" ) ) )
        return wxS( "Inductor" );

    for( const wxString& keyword : { wxS( "fet" ), wxS( "transistor" ), wxS( "igbt" ) } )
    {
        if( contains( aCatalog, keyword ) )
            return wxS( "Transistor" );
    }

    if( contains( aParentCatalog, wxS( "relay" ) ) )
        return wxS( "Relay" );

    if( contains( aParentCatalog, wxS( "switches" ) ) )
        return wxS( "Switch" );

    if( contains( aParentCatalog, wxS( "connector" ) ) )
        return wxS( "Connector" );

    if( contains( aCatalog, wxS( "batter" ) ) )
        return wxS( "Battery" );

    if( contains( aCatalog, wxS( "transformer" ) ) )
        return wxS( "Transformer" );

    return wxS( "IC" );
}


/// The part's type parameter (Capacitor Type, Diode Type, ...), from its category and description
std::pair<wxString, wxString> typeParamOf( const wxString& aClass, const wxString& aParentCatalog,
                                           const wxString& aCatalog, const wxString& aDescription,
                                           const std::map<wxString, wxString>& aLcsc )
{
    auto lcsc = [&]( const wxString& aName ) -> wxString
    {
        for( const auto& [name, value] : aLcsc )
        {
            if( name.CmpNoCase( aName ) == 0 )
                return value;
        }

        return wxEmptyString;
    };

    const wxString both = aCatalog + wxS( " " ) + aDescription;

    if( aClass == wxS( "Capacitor" ) )
    {
        wxString type;

        if( contains( both, wxS( "tantalum" ) ) )
            type = contains( both, wxS( "polymer" ) ) ? wxS( "Tantalum Polymer" ) : wxS( "Tantalum" );
        else if( contains( both, wxS( "polymer" ) ) )
            type = wxS( "Aluminum Polymer" );
        else if( contains( both, wxS( "electrolytic" ) ) || contains( aDescription, wxS( "CAP ALUM" ) ) )
            type = wxS( "Aluminum Electrolytic" );
        else if( contains( both, wxS( "super" ) ) || contains( both, wxS( "double layer" ) ) )
            type = wxS( "Supercapacitor" );
        else if( contains( both, wxS( "film" ) ) )
            type = wxS( "Film" );
        else if( contains( both, wxS( "mica" ) ) )
            type = wxS( "Mica" );
        else if( contains( both, wxS( "disc" ) ) )
            type = wxS( "Ceramic Disc" );
        else if( contains( both, wxS( "ceramic" ) ) || contains( aDescription, wxS( "CAP CER" ) ) )
            type = wxS( "MLCC" );

        return { wxS( "Capacitor Type" ), type };
    }

    if( aClass == wxS( "Resistor" ) )
    {
        wxString type;

        if( contains( both, wxS( "current sense" ) ) || contains( both, wxS( "shunt" ) ) )
            type = wxS( "Current Sense" );
        else if( contains( both, wxS( "trimmer" ) ) )
            type = wxS( "Trimmer" );
        else if( contains( both, wxS( "potentiometer" ) ) )
            type = wxS( "Potentiometer" );
        else if( contains( both, wxS( "array" ) ) || contains( both, wxS( "network" ) ) )
            type = wxS( "Array" );
        else
            type = lcsc( wxS( "Type" ) );

        type.Replace( wxS( " Resistors" ), wxEmptyString );
        type.Replace( wxS( " Resistor" ), wxEmptyString );
        return { wxS( "Resistor Type" ), type };
    }

    if( aClass == wxS( "Inductor" ) )
    {
        wxString lcscType = lcsc( wxS( "Type" ) );
        wxString type;

        if( contains( both, wxS( "common mode" ) ) )
            type = wxS( "Common Mode Choke" );
        else if( contains( both, wxS( "coupled" ) ) )
            type = wxS( "Coupled" );
        else if( contains( lcscType, wxS( "high-frequency" ) ) || contains( lcscType, wxS( "multilayer" ) )
                 || contains( lcscType, wxS( "thin film" ) ) )
            type = wxS( "RF" );
        else if( !lcscType.IsEmpty() || contains( both, wxS( "power" ) ) )
            type = wxS( "Power" );

        return { wxS( "Inductor Type" ), type };
    }

    if( aClass == wxS( "Diode" ) )
    {
        wxString type;

        if( contains( both, wxS( "zener" ) ) )
            type = wxS( "Zener" );
        else if( contains( both, wxS( "tvs" ) ) || contains( both, wxS( "esd" ) ) )
            type = wxS( "TVS" );
        else if( contains( both, wxS( "bridge" ) ) )
            type = wxS( "Bridge Rectifier" );
        else if( contains( both, wxS( "schottky" ) ) )
            type = wxS( "Schottky" );
        else if( contains( both, wxS( "fast" ) ) || contains( both, wxS( "recovery" ) ) )
            type = wxS( "Fast Recovery" );
        else if( contains( both, wxS( "switching" ) ) || !lcsc( wxS( "Reverse Recovery Time (trr)" ) ).IsEmpty() )
            type = wxS( "Switching" );
        else
            type = wxS( "Rectifier" );

        return { wxS( "Diode Type" ), type };
    }

    if( aClass == wxS( "Transistor" ) )
    {
        const wxString polarity = both + wxS( " " ) + lcsc( wxS( "Type" ) ) + wxS( " " ) + lcsc( wxS( "Number" ) );
        const bool     pType = contains( polarity, wxS( "P-CH" ) ) || contains( polarity, wxS( "P-Channel" ) );
        wxString       type;

        if( contains( both, wxS( "IGBT" ) ) )
            type = wxS( "IGBT" );
        else if( contains( both, wxS( "JFET" ) ) )
            type = pType ? wxS( "P-Channel JFET" ) : wxS( "N-Channel JFET" );
        else if( contains( both, wxS( "MOSFET" ) ) || contains( both, wxS( "FET" ) ) )
            type = pType ? wxS( "P-Channel MOSFET" ) : wxS( "N-Channel MOSFET" );
        else if( contains( polarity, wxS( "PNP" ) ) )
            type = wxS( "PNP" );
        else if( contains( polarity, wxS( "NPN" ) ) )
            type = wxS( "NPN" );

        return { wxS( "Transistor Type" ), type };
    }

    if( aClass == wxS( "Crystal / Oscillator" ) )
    {
        wxString type;

        if( contains( both, wxS( "TCXO" ) ) )
            type = wxS( "TCXO" );
        else if( contains( both, wxS( "VCXO" ) ) )
            type = wxS( "VCXO" );
        else if( contains( both, wxS( "MEMS" ) ) )
            type = wxS( "MEMS Oscillator" );
        else if( contains( both, wxS( "resonator" ) ) )
            type = wxS( "Ceramic Resonator" );
        else if( contains( both, wxS( "oscillator" ) ) )
            type = wxS( "Oscillator (XO)" );
        else if( contains( both, wxS( "crystal" ) ) )
            type = wxS( "Crystal" );

        return { wxS( "Frequency Type" ), type };
    }

    if( aClass == wxS( "Fuse" ) )
    {
        wxString type;

        if( contains( both, wxS( "PTC" ) ) || contains( both, wxS( "resettable" ) ) )
            type = wxS( "Resettable (PTC)" );
        else if( contains( both, wxS( "thermal" ) ) )
            type = wxS( "Thermal" );
        else if( contains( both, wxS( "slow" ) ) || contains( both, wxS( "time delay" ) ) )
            type = wxS( "Slow Blow" );
        else if( contains( both, wxS( "fast" ) ) )
            type = wxS( "Fast Blow" );

        return { wxS( "Fuse Type" ), type };
    }

    if( aClass == wxS( "Switch" ) )
    {
        wxString type;

        for( const wxString& kind : { wxS( "Tactile" ), wxS( "Slide" ), wxS( "Toggle" ), wxS( "Rocker" ),
                                      wxS( "DIP" ), wxS( "Rotary" ) } )
        {
            if( contains( both, kind ) )
            {
                type = kind;
                break;
            }
        }

        if( type.IsEmpty() && contains( both, wxS( "push" ) ) )
            type = wxS( "Push Button" );

        return { wxS( "Switch Type" ), type };
    }

    if( aClass == wxS( "Connector" ) )
    {
        wxString mounting = lcsc( wxS( "Mounting Type" ) );

        if( contains( mounting, wxS( "right angle" ) ) )
            return { wxS( "Orientation" ), wxS( "Right Angle" ) };
        else if( contains( mounting, wxS( "vertical" ) ) )
            return { wxS( "Orientation" ), wxS( "Vertical" ) };

        return { wxS( "Orientation" ), wxEmptyString };
    }

    if( aClass == wxS( "IC" ) )
    {
        const wxString chip = lcsc( wxS( "ChipType" ) );
        wxString       type;

        if( contains( aCatalog, wxS( "comparator" ) ) )
            type = wxS( "Comparator" );
        else if( contains( aCatalog, wxS( "audio amplifier" ) ) || contains( aCatalog, wxS( "class d" ) ) )
            type = wxS( "Audio Amplifier" );
        else if( contains( aCatalog, wxS( "op amp" ) ) || contains( aCatalog, wxS( "instrumentation" ) ) )
            type = contains( aDescription, wxS( "instrumentation" ) ) ? wxS( "Instrumentation Amp" ) : wxS( "Op Amp" );
        else if( contains( aDescription, wxS( "codec" ) ) )
            type = wxS( "Audio Codec" );
        else if( contains( aCatalog, wxS( "analog to digital" ) ) || contains( aCatalog, wxS( "(adc)" ) ) )
            type = wxS( "ADC" );
        else if( contains( aCatalog, wxS( "digital to analog" ) ) || contains( aCatalog, wxS( "(dac)" ) ) )
            type = wxS( "DAC" );

        if( type.IsEmpty() && contains( aCatalog, wxS( "adcs/dacs" ) ) )
        {
            const bool dac = contains( chip, wxS( "decoder" ) ) || contains( aDescription, wxS( "DAC" ) )
                             || contains( aDescription, wxS( "digital-to-analog" ) );
            const bool adc = contains( chip, wxS( "analog-to-digital" ) ) || contains( aDescription, wxS( "ADC" ) )
                             || contains( aDescription, wxS( "analog-to-digital" ) );

            if( dac && adc )
                type = wxS( "Audio Codec" );
            else if( dac )
                type = wxS( "DAC" );
            else if( adc )
                type = wxS( "ADC" );
        }

        if( type.IsEmpty() )
        {
            if( contains( aCatalog, wxS( "voltage reference" ) ) )
                type = wxS( "Voltage Reference" );
            else if( contains( aCatalog, wxS( "linear" ) ) || contains( aCatalog, wxS( "LDO" ) ) )
                type = wxS( "Linear Regulator" );
            else if( contains( aCatalog, wxS( "switching" ) ) || contains( aCatalog, wxS( "DC DC" ) )
                     || contains( aCatalog, wxS( "DC-DC" ) ) )
                type = wxS( "Switching Regulator" );
            else if( contains( aCatalog, wxS( "gate driver" ) ) )
                type = wxS( "Gate Driver" );
            else if( contains( aCatalog, wxS( "microcontroller" ) ) )
                type = wxS( "Microcontroller" );
            else if( contains( aParentCatalog, wxS( "memory" ) ) )
                type = wxS( "Memory" );
            else if( contains( aParentCatalog, wxS( "interface" ) ) )
                type = wxS( "Interface" );
            else if( contains( aParentCatalog, wxS( "logic" ) ) )
                type = wxS( "Logic" );
            else if( contains( aParentCatalog, wxS( "sensor" ) ) )
                type = wxS( "Sensor" );
        }

        return { wxS( "IC Type" ), type };
    }

    return {};
}


/// A sample rate LCSC gives in Hz, in samples per second: "96000Hz" -> "96kSPS", "860Hz" -> "860SPS"
wxString sampleRate( const wxString& aText )
{
    static const wxRegEx freq( wxS( "^([0-9.]+) *([kMG]?)Hz$" ) );

    double value = 0;

    if( !freq.Matches( aText ) || !freq.GetMatch( aText, 1 ).ToCDouble( &value ) )
        return aText;

    const wxString prefix = freq.GetMatch( aText, 2 );
    value *= prefix == wxS( "k" ) ? 1e3 : prefix == wxS( "M" ) ? 1e6 : prefix == wxS( "G" ) ? 1e9 : 1;

    for( const auto& [unit, scale] : { std::pair{ "G", 1e9 }, { "M", 1e6 }, { "k", 1e3 }, { "", 1.0 } } )
    {
        if( value >= scale )
            return wxString::FromCDouble( value / scale ) + wxString::FromUTF8( unit ) + wxS( "SPS" );
    }

    return aText;
}


/// \a aCurrent ("700uA", "1.2mA") divided by \a aCount, in the most readable unit ("350µA"), or
/// empty when it is not a plain current
wxString divideCurrent( const wxString& aCurrent, long aCount )
{
    static const wxRegEx current( wxString::FromUTF8( "^([0-9.]+) *(nA|uA|\xC2\xB5" "A|\xCE\xBC" "A|mA|A)$" ) );

    double value = 0;

    if( aCount < 1 || !current.Matches( aCurrent ) || !current.GetMatch( aCurrent, 1 ).ToCDouble( &value ) )
        return wxEmptyString;

    const wxString unit = current.GetMatch( aCurrent, 2 );
    value *= unit == wxS( "A" ) ? 1 : unit == wxS( "mA" ) ? 1e-3 : unit == wxS( "nA" ) ? 1e-9 : 1e-6;
    value /= aCount;

    const std::pair<wxString, double> prefixes[] = { { wxS( "" ), 1.0 },
                                                     { wxS( "m" ), 1e-3 },
                                                     { wxString::FromUTF8( "\xC2\xB5" ), 1e-6 },
                                                     { wxS( "n" ), 1e-9 } };

    for( const auto& [prefix, scale] : prefixes )
    {
        if( value >= scale * 0.9995 || scale == 1e-9 )
            return wxString::FromUTF8( fmt::format( "{:.3g}", value / scale ) ) + prefix + wxS( "A" );
    }

    return wxEmptyString;
}


/**
 * Turn LCSC value \a aValue, listed under \a aLcscName and mapped to \a aField, into field values.
 * Some LCSC values pack two parameters ("Resolution(Bits) = 860Hz;16") or say things their own way.
 */
std::vector<std::pair<wxString, wxString>> normalizeValue( const wxString& aField, const wxString& aLcscName,
                                                           const wxString& aValue )
{
    static const wxRegEx digits( wxS( "^[0-9]+$" ) );
    static const wxRegEx bits( wxS( "^([0-9]+) *bit$" ), wxRE_ICASE );
    static const wxRegEx leading( wxS( "^([0-9]+)" ) );
    static const wxRegEx symmetric( wxS( "^-([0-9.]+V)~\\+?([0-9.]+V)$" ) );
    static const wxRegEx split( wxS( "^\\+?([0-9.]+V)~\\+?([0-9.]+V);-[0-9.]+V~-[0-9.]+V$" ) );

    const wxString pm = wxString::FromUTF8( "\xC2\xB1" );   // ±

    if( aField == wxS( "Resolution" ) )
    {
        std::vector<std::pair<wxString, wxString>> out;

        for( wxString token : wxSplit( aValue, ';' ) )
        {
            token.Trim( true ).Trim( false );

            if( digits.Matches( token ) )
                out.emplace_back( wxS( "Resolution" ), token + wxS( "-bit" ) );
            else if( token.Lower().EndsWith( wxS( "hz" ) ) || token.Lower().EndsWith( wxS( "sps" ) ) )
                out.emplace_back( wxS( "Sample Rate" ), sampleRate( token ) );
        }

        return out;
    }

    if( aField == wxS( "ADC" ) && bits.Matches( aValue ) )
        return { { aField, bits.GetMatch( aValue, 1 ) + wxS( "-bit" ) } };

    if( aField == wxS( "Rail-to-Rail" ) )
    {
        const bool in = contains( aValue, wxS( "input" ) );
        const bool out = contains( aValue, wxS( "output" ) );

        wxString value = aValue;

        if( in || out )
            value = in && out ? wxS( "Input/Output" ) : in ? wxS( "Input" ) : wxS( "Output" );

        return { { aField, value } };
    }

    // "400V/ms" -> "0.4V/µs", as datasheets give it
    if( aField == wxS( "Slew Rate" ) && aValue.EndsWith( wxS( "V/ms" ) ) )
    {
        double value = 0;

        if( aValue.BeforeLast( 'V' ).ToCDouble( &value ) )
            return { { aField, wxString::FromCDouble( value / 1000 ) + wxString::FromUTF8( "V/\xC2\xB5s" ) } };
    }

    if( aField == wxS( "Vref" ) && contains( aValue, wxS( "built-in" ) ) )
        return { { aField, wxS( "Internal" ) } };

    if( aField == wxS( "Channels" ) && leading.Matches( aValue ) )
        return { { aField, leading.GetMatch( aValue, 1 ) } };

    if( aField == wxS( "Dual Supply Voltage" ) )
    {
        if( symmetric.Matches( aValue ) && symmetric.GetMatch( aValue, 1 ) == symmetric.GetMatch( aValue, 2 ) )
            return { { aField, pm + symmetric.GetMatch( aValue, 1 ) + wxS( " max" ) } };

        if( split.Matches( aValue ) )
            return { { aField, pm + split.GetMatch( aValue, 1 ) + wxS( "~" ) + pm + split.GetMatch( aValue, 2 ) } };
    }

    // Regulators list only their maximum input voltage
    if( aLcscName.CmpNoCase( wxS( "Operating Voltage" ) ) == 0 && !aValue.Contains( wxS( "~" ) ) )
        return { { aField, aValue + wxS( " max" ) } };

    return { { aField, aValue } };
}


/// <KiCad user settings>/jicad_part_params.json: values read off datasheets, by LCSC part number
wxFileName datasheetStorePath()
{
    return wxFileName( PATHS::CalculateUserSettingsPath( false ), wxS( "jicad_part_params.json" ) );
}


/// The datasheet values recorded for \a aPartNumber (re-read every time: the skill adds to it)
std::map<wxString, wxString> datasheetValues( const wxString& aPartNumber )
{
    std::map<wxString, wxString> values;
    wxFileName                   path = datasheetStorePath();

    if( !path.FileExists() )
        return values;

    std::ifstream   stream( path.GetFullPath().fn_str() );
    nlohmann::json  store = nlohmann::json::parse( stream, nullptr, false );
    const std::string key = aPartNumber.Upper().ToStdString();

    if( store.is_discarded() || !store.is_object() || !store.contains( key ) || !store.at( key ).is_object() )
        return values;

    for( const auto& [name, value] : store.at( key ).items() )
    {
        if( !value.is_string() )
            continue;

        wxString text = wxString::FromUTF8( value.get<std::string>() ).Trim( true ).Trim( false );

        // "n/a" records that the parameter does not apply to the part
        if( !text.IsEmpty() && text.CmpNoCase( wxS( "n/a" ) ) != 0 && text.CmpNoCase( wxS( "na" ) ) != 0 )
            values[wxString::FromUTF8( name )] = text;
    }

    return values;
}


/// LCSC writes "-" for unknown values and ℃, which many fonts lack, for degrees Celsius
wxString cleanValue( wxString aValue )
{
    aValue.Trim( true ).Trim( false );

    if( aValue == wxS( "-" ) || aValue == wxS( "--" ) )
        return wxEmptyString;

    aValue.Replace( wxString::FromUTF8( "\xE2\x84\x83" ), wxString::FromUTF8( "\xC2\xB0" "C" ) );
    return aValue;
}


bool httpGet( const wxString& aUrl, std::string& aBody, wxString& aError )
{
    KICAD_CURL_EASY curl;

    curl.SetURL( aUrl.ToStdString() );
    curl.SetUserAgent( LCSC_USER_AGENT );
    curl.SetFollowRedirects( true );
    curl.SetConnectTimeout( 10 );
    curl.SetStallTimeout( 1, 20 );

    int result = curl.Perform();

    if( result != 0 )
    {
        aError = wxString::Format( _( "Could not reach LCSC: %s" ), curl.GetErrorText( result ) );
        return false;
    }

    if( int status = curl.GetResponseStatusCode(); status != 200 )
    {
        aError = wxString::Format( _( "LCSC answered with HTTP %d." ), status );
        return false;
    }

    aBody = curl.GetBuffer();
    return true;
}


/// Field names under which symbols carry an LCSC part number
const std::vector<wxString> PART_NUMBER_FIELDS = { wxS( "LCSC" ), wxS( "LCSC Part" ), wxS( "LCSC Part #" ),
                                                   wxS( "LCSC Part Number" ), wxS( "JLCPCB Part #" ),
                                                   wxS( "JLC" ), wxS( "Supplier Part" ) };

} // namespace


/**
 * The parameters LCSC lists for  aPartNumber, in schema order, and the part type they belong to.
 * Answers, "no such part" included, are cached for the session; network failures are not.
 */
static bool fetchFromLcsc( const wxString& aPartNumber, PART_PARAM_VALUES& aValues, wxString& aPartClass,
                           wxString& aError )
{
    struct CACHED
    {
        bool              ok;
        PART_PARAM_VALUES values;
        wxString          partClass;
        wxString          error;
    };

    static std::map<wxString, CACHED> s_cache;

    const wxString partNumber = aPartNumber.Upper();

    if( auto it = s_cache.find( partNumber ); it != s_cache.end() )
    {
        aValues = it->second.values;
        aPartClass = it->second.partClass;
        aError = it->second.error;
        return it->second.ok;
    }

    std::string body;

    if( !httpGet( wxString::Format( LCSC_DETAIL_URL, partNumber ), body, aError ) )
        return false;   // not cached: a network failure is worth retrying

    nlohmann::json doc = nlohmann::json::parse( body, nullptr, false );

    if( doc.is_discarded() || !doc.is_object() || !doc.contains( "result" ) || !doc.at( "result" ).is_object() )
    {
        aError = wxString::Format( _( "LCSC has no part %s." ), partNumber );
        s_cache[partNumber] = { false, {}, wxEmptyString, aError };
        return false;
    }

    const nlohmann::json& part = doc.at( "result" );

    auto text = [&]( const char* aKey ) -> wxString
    {
        if( part.contains( aKey ) && part.at( aKey ).is_string() )
            return wxString::FromUTF8( part.at( aKey ).get<std::string>() );

        return wxEmptyString;
    };

    std::map<wxString, wxString> lcsc;

    if( part.contains( "paramVOList" ) && part.at( "paramVOList" ).is_array() )
    {
        for( const nlohmann::json& param : part.at( "paramVOList" ) )
        {
            if( !param.is_object() || !param.contains( "paramNameEn" ) || !param.contains( "paramValueEn" )
                || !param.at( "paramNameEn" ).is_string() || !param.at( "paramValueEn" ).is_string() )
            {
                continue;
            }

            wxString value = cleanValue( wxString::FromUTF8( param.at( "paramValueEn" ).get<std::string>() ) );

            if( !value.IsEmpty() )
                lcsc[wxString::FromUTF8( param.at( "paramNameEn" ).get<std::string>() ).Trim()] = value;
        }
    }

    const wxString catalog = text( "catalogName" );
    const wxString parent = text( "parentCatalogName" );
    const wxString partClass = partClassOf( parent, catalog );

    // Collect by field name; the first source of a value wins
    std::map<wxString, wxString> fields;

    if( auto [name, value] = typeParamOf( partClass, parent, catalog, text( "productNameEn" ), lcsc ); !value.IsEmpty() )
        fields[name] = value;

    for( const LCSC_PARAM_MAP& map : LCSC_PARAM_MAPS )
    {
        if( strcmp( map.m_Class, "*" ) != 0 && partClass != wxString::FromUTF8( map.m_Class ) )
            continue;

        const wxString field = wxString::FromUTF8( map.m_Field );

        if( fields.contains( field ) )
            continue;

        for( const auto& [name, value] : lcsc )
        {
            if( name.CmpNoCase( wxString::FromUTF8( map.m_LcscName ) ) == 0 )
            {
                for( const auto& [normalField, normalValue] : normalizeValue( field, name, value ) )
                    fields.emplace( normalField, normalValue );

                break;
            }
        }
    }

    if( wxString maker = cleanValue( text( "brandNameEn" ) ); !maker.IsEmpty() )
        fields[wxS( "Manufacturer" )] = maker;

    if( wxString mpn = cleanValue( text( "productModel" ) ); !mpn.IsEmpty() )
        fields[wxS( "Manufacturer Part" )] = mpn;

    // LCSC separates the entries of a list (Rds(on) at several Vgs, interfaces) with ";"
    for( auto& [name, value] : fields )
        value.Replace( wxS( ";" ), wxS( ", " ) );

    // LCSC gives an amplifier's supply current for the whole package; the schema has it per
    // amplifier (or comparator), as datasheets do
    if( auto type = fields.find( wxS( "IC Type" ) ), supply = fields.find( wxS( "Supply Current" ) );
        type != fields.end() && supply != fields.end() )
    {
        const wxString kind = type->second.Lower();
        const bool     comparator = kind.Contains( wxS( "comparator" ) );

        if( comparator || kind.Contains( wxS( "op amp" ) ) || kind.Contains( wxS( "instrumentation" ) ) )
        {
            long channels = 1;

            if( auto it = fields.find( wxS( "Channels" ) ); it != fields.end() )
                it->second.ToLong( &channels );

            if( wxString perAmp = divideCurrent( supply->second, channels ); !perAmp.IsEmpty() )
            {
                fields.emplace( comparator ? wxS( "Supply Current per Comparator" ) : wxS( "Supply Current per Amp" ),
                                perAmp );
                fields.erase( supply );
            }
        }
    }

    // Hand them out in schema order, anything the schema lacks last
    aValues.clear();

    auto take = [&]( const wxString& aName )
    {
        if( auto it = fields.find( aName ); it != fields.end() )
        {
            aValues.emplace_back( it->first, it->second );
            fields.erase( it );
        }
    };

    if( const PART_CLASS_DEF* classDef = FindPartClass( partClass ) )
    {
        for( const PART_PARAM_DEF& param : classDef->m_Params )
            take( param.m_Name );
    }

    for( const auto& [name, value] : fields )
        aValues.emplace_back( name, value );

    aPartClass = partClass;
    aError.clear();
    s_cache[partNumber] = { true, aValues, partClass, wxEmptyString };
    return true;
}


bool FetchLcscPartParams( const wxString& aPartNumber, PART_PARAM_VALUES& aValues, wxString& aError )
{
    wxString partClass;
    bool     fromLcsc = fetchFromLcsc( aPartNumber, aValues, partClass, aError );

    // Values read off the datasheet fill what LCSC does not list, and win where both have one
    std::map<wxString, wxString> datasheet = datasheetValues( aPartNumber );

    if( datasheet.empty() )
        return fromLcsc;

    for( auto& [name, value] : aValues )
    {
        if( auto it = datasheet.find( name ); it != datasheet.end() )
        {
            value = it->second;
            datasheet.erase( it );
        }
    }

    for( const auto& [name, value] : datasheet )
        aValues.emplace_back( name, value );

    if( const PART_CLASS_DEF* classDef = FindPartClass( partClass ) )
    {
        auto rank = [&]( const wxString& aName ) -> size_t
        {
            for( size_t ii = 0; ii < classDef->m_Params.size(); ++ii )
            {
                if( classDef->m_Params[ii].m_Name == aName )
                    return ii;
            }

            return classDef->m_Params.size();
        };

        std::stable_sort( aValues.begin(), aValues.end(),
                          [&]( const auto& aA, const auto& aB ) { return rank( aA.first ) < rank( aB.first ); } );
    }

    aError.clear();
    return true;
}


bool ApplyLcscPartParams( LIB_SYMBOL& aSymbol, const wxString& aPartNumber, wxString& aError )
{
    PART_PARAM_VALUES values;

    if( !FetchLcscPartParams( aPartNumber, values, aError ) )
        return false;

    for( const auto& [name, value] : values )
    {
        SCH_FIELD* field = aSymbol.FindFieldCaseInsensitive( name );

        // A value LCSC's EasyEDA symbol already carries under another common name is updated there
        if( const PART_PARAM_DEF* param = FindPartParamDef( name ); !field && param )
        {
            for( const wxString& alias : param->m_Aliases )
            {
                if( ( field = aSymbol.FindFieldCaseInsensitive( alias ) ) != nullptr )
                    break;
            }
        }

        if( field && field->IsMandatory() )
            continue;

        if( !field )
        {
            field = new SCH_FIELD( &aSymbol, FIELD_T::USER, name );
            field->SetVisible( false );
            aSymbol.AddField( field );
        }

        field->SetText( value );
    }

    return true;
}


bool FillMissingLcscPartParams( SCH_SYMBOL& aSymbol )
{
    wxString partNumber;

    for( const wxString& fieldName : PART_NUMBER_FIELDS )
    {
        if( const SCH_FIELD* field = aSymbol.FindFieldCaseInsensitive( fieldName ) )
        {
            partNumber = JlcPartNumberFromText( field->GetText() );

            if( !partNumber.IsEmpty() )
                break;
        }
    }

    if( partNumber.IsEmpty() )
        return false;

    // Symbols from a library that already carries the parameters need no lookup
    if( const PART_CLASS_DEF* partClass = ClassifyPart( aSymbol ) )
    {
        for( const PART_PARAM_DEF& param : partClass->m_Params )
        {
            if( param.m_Name != wxS( "Manufacturer" ) && param.m_Name != wxS( "Manufacturer Part" )
                && FindPartParamField( aSymbol, param ) )
            {
                return false;
            }
        }
    }

    PART_PARAM_VALUES values;
    wxString          error;

    if( !FetchLcscPartParams( partNumber, values, error ) )
    {
        wxLogTrace( wxS( "KICAD_JLC" ), wxS( "Part parameters for %s: %s" ), partNumber, error );
        return false;
    }

    bool added = false;

    for( const auto& [name, value] : values )
    {
        const PART_PARAM_DEF* param = FindPartParamDef( name );

        if( ( param && FindPartParamField( aSymbol, *param ) ) || aSymbol.FindFieldCaseInsensitive( name ) )
            continue;

        SCH_FIELD field( &aSymbol, FIELD_T::USER, name );
        field.SetText( value );
        field.SetVisible( false );

        if( const SCH_FIELD* valueField = aSymbol.GetField( FIELD_T::VALUE ) )
        {
            field.SetPosition( valueField->GetPosition() );
            field.SetTextSize( valueField->GetTextSize() );
        }

        aSymbol.AddField( field );
        added = true;
    }

    return added;
}
