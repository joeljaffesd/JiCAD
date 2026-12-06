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

#include "part_parameters.h"

#include <base_units.h>
#include <properties/property.h>
#include <refdes_utils.h>
#include <sch_field.h>
#include <sch_symbol.h>
#include <schematic.h>

#include <algorithm>
#include <map>


// --- The schema ---------------------------------------------------------------------------------
//
// Parameter names double as field names, so they are kept short and conventional; a parameter's
// aliases pick up fields that libraries (EasyEDA/LCSC, Digi-Key, ...) already store it under.

namespace
{

using CHOICES = std::vector<wxString>;

PART_PARAM_DEF param( const wxString& aName, const wxString& aHint, CHOICES aChoices = {},
                      CHOICES aAliases = {} )
{
    PART_PARAM_DEF def;
    def.m_Name = aName;
    def.m_Hint = aHint;
    def.m_Choices = std::move( aChoices );
    def.m_Aliases = std::move( aAliases );
    return def;
}


/// A parameter that applies only once \a aDependsOn's value contains one of \a aWhenAnyOf
PART_PARAM_DEF when( const wxString& aDependsOn, CHOICES aWhenAnyOf, PART_PARAM_DEF aDef )
{
    aDef.m_DependsOn = aDependsOn;
    aDef.m_WhenAnyOf = std::move( aWhenAnyOf );
    return aDef;
}


/// A parameter that applies unless  aDependsOn's value contains one of  aKeywords
PART_PARAM_DEF unless( const wxString& aDependsOn, CHOICES aKeywords, PART_PARAM_DEF aDef )
{
    aDef = when( aDependsOn, std::move( aKeywords ), std::move( aDef ) );
    aDef.m_Unless = true;
    return aDef;
}


// Parameters shared by several part types
PART_PARAM_DEF voltageRating( const wxString& aHint )
{
    return param( wxS( "Voltage Rating" ), aHint, {}, { wxS( "Voltage" ), wxS( "Rated Voltage" ),
                                                        wxS( "Voltage Rated" ), wxS( "Max Voltage" ) } );
}

PART_PARAM_DEF currentRating( const wxString& aHint )
{
    return param( wxS( "Current Rating" ), aHint, {}, { wxS( "Rated Current" ), wxS( "Current" ) } );
}

PART_PARAM_DEF tolerance( const wxString& aHint, CHOICES aChoices )
{
    return param( wxS( "Tolerance" ), aHint, std::move( aChoices ) );
}

PART_PARAM_DEF operatingTemp()
{
    return param( wxS( "Operating Temperature" ), wxS( "-55°C ~ +125°C" ), {},
                  { wxS( "Operating Temp" ), wxS( "Temperature Range" ) } );
}

PART_PARAM_DEF powerRating( const wxString& aHint, CHOICES aChoices = {} )
{
    return param( wxS( "Power Rating" ), aHint, aChoices, { wxS( "Power" ), wxS( "Power(Watts)" ),
                                                            wxS( "Power Dissipation" ) } );
}

PART_PARAM_DEF dcr( const wxString& aHint )
{
    return param( wxS( "DCR" ), aHint, {}, { wxS( "DC Resistance" ), wxS( "DC Resistance (DCR)" ) } );
}

PART_PARAM_DEF esr( const wxString& aHint )
{
    return param( wxS( "ESR" ), aHint, {}, { wxS( "Equivalent Series Resistance" ),
                                             wxS( "Equivalent Series Resistance (ESR)" ) } );
}


const CHOICES CAP_TYPES = { wxS( "MLCC" ), wxS( "Ceramic Disc" ), wxS( "Aluminum Electrolytic" ),
                            wxS( "Aluminum Polymer" ), wxS( "Tantalum" ), wxS( "Tantalum Polymer" ),
                            wxS( "Film" ), wxS( "Mica" ), wxS( "Supercapacitor" ) };

const CHOICES CERAMIC = { wxS( "MLCC" ), wxS( "Ceramic" ) };
const CHOICES WET_CAPS = { wxS( "Electrolytic" ), wxS( "Polymer" ), wxS( "Tantalum" ), wxS( "Super" ) };
const CHOICES CONTACT_FORMS = { wxS( "SPST-NO" ), wxS( "SPST-NC" ), wxS( "SPDT" ), wxS( "DPST" ), wxS( "DPDT" ) };


std::vector<PART_CLASS_DEF> buildSchema()
{
    std::vector<PART_CLASS_DEF> schema;

    schema.push_back( { wxS( "Resistor" ), {
        tolerance( wxS( "1%" ), { wxS( "0.01%" ), wxS( "0.05%" ), wxS( "0.1%" ), wxS( "0.25%" ), wxS( "0.5%" ),
                     wxS( "1%" ), wxS( "2%" ), wxS( "5%" ), wxS( "10%" ), wxS( "20%" ) } ),
        powerRating( wxS( "1/10W" ), { wxS( "1/20W" ), wxS( "1/16W" ), wxS( "1/10W" ), wxS( "1/8W" ),
                                      wxS( "1/4W" ), wxS( "1/2W" ), wxS( "1W" ), wxS( "2W" ), wxS( "3W" ),
                                      wxS( "5W" ) } ),
        voltageRating( wxS( "75V" ) ),
        param( wxS( "Temperature Coefficient" ), wxS( "±100ppm/°C" ),
               { wxS( "±5ppm/°C" ), wxS( "±10ppm/°C" ), wxS( "±25ppm/°C" ), wxS( "±50ppm/°C" ),
                 wxS( "±100ppm/°C" ), wxS( "±200ppm/°C" ), wxS( "±400ppm/°C" ) },
               { wxS( "TCR" ), wxS( "Tempco" ) } ),
        param( wxS( "Resistor Type" ), wxS( "Thick Film" ),
               { wxS( "Thick Film" ), wxS( "Thin Film" ), wxS( "Metal Film" ), wxS( "Carbon Film" ),
                 wxS( "Metal Oxide" ), wxS( "Wirewound" ), wxS( "Current Sense" ), wxS( "Array" ),
                 wxS( "Potentiometer" ), wxS( "Trimmer" ) },
               { wxS( "Type" ), wxS( "Technology" ) } ),
        when( wxS( "Resistor Type" ), { wxS( "Potentiometer" ), wxS( "Trimmer" ) },
              param( wxS( "Taper" ), wxS( "Linear (B)" ),
                     { wxS( "Linear (B)" ), wxS( "Logarithmic (A)" ), wxS( "Reverse Log (C)" ) } ) ),
        when( wxS( "Resistor Type" ), { wxS( "Current Sense" ), wxS( "Wirewound" ) },
              param( wxS( "Inductance" ), wxS( "<1nH" ) ) ),
        operatingTemp(),
    } } );

    schema.push_back( { wxS( "Capacitor" ), {
        param( wxS( "Capacitor Type" ), wxS( "MLCC" ), CAP_TYPES, { wxS( "Type" ), wxS( "Technology" ) } ),
        voltageRating( wxS( "50V" ) ),
        tolerance( wxS( "10%" ), { wxS( "±0.1pF" ), wxS( "±0.25pF" ), wxS( "±0.5pF" ), wxS( "1%" ), wxS( "2%" ),
                     wxS( "5%" ), wxS( "10%" ), wxS( "20%" ), wxS( "-20%/+80%" ) } ),
        when( wxS( "Capacitor Type" ), CERAMIC,
              param( wxS( "Dielectric" ), wxS( "X7R" ),
                     { wxS( "C0G (NP0)" ), wxS( "X5R" ), wxS( "X6S" ), wxS( "X7R" ), wxS( "X7S" ),
                       wxS( "X7T" ), wxS( "X8R" ), wxS( "Y5V" ), wxS( "Z5U" ) },
                     { wxS( "Temperature Coefficient" ), wxS( "Temperature Characteristic" ) } ) ),
        when( wxS( "Capacitor Type" ), { wxS( "Film" ) },
              param( wxS( "Dielectric" ), wxS( "Polypropylene (PP)" ),
                     { wxS( "Polyester (PET)" ), wxS( "Polypropylene (PP)" ),
                       wxS( "Polyphenylene Sulfide (PPS)" ), wxS( "Polyethylene Naphthalate (PEN)" ),
                       wxS( "Polystyrene (PS)" ) } ) ),
        when( wxS( "Capacitor Type" ), WET_CAPS, esr( wxS( "50mΩ @ 100kHz" ) ) ),
        when( wxS( "Capacitor Type" ),
              { wxS( "Electrolytic" ), wxS( "Polymer" ), wxS( "Tantalum" ), wxS( "Film" ) },
              param( wxS( "Ripple Current" ), wxS( "1.2A @ 100kHz" ) ) ),
        when( wxS( "Capacitor Type" ), { wxS( "Electrolytic" ), wxS( "Polymer" ), wxS( "Super" ) },
              param( wxS( "Lifetime" ), wxS( "2000h @ 105°C" ), {}, { wxS( "Lifetime @ Temp." ) } ) ),
        when( wxS( "Capacitor Type" ), { wxS( "Electrolytic" ), wxS( "Tantalum" ), wxS( "Super" ) },
              param( wxS( "Leakage Current" ), wxS( "3µA" ) ) ),
        operatingTemp(),
    } } );

    schema.push_back( { wxS( "Inductor" ), {
        tolerance( wxS( "±20%" ), { wxS( "±5%" ), wxS( "±10%" ), wxS( "±20%" ), wxS( "±30%" ) } ),
        currentRating( wxS( "2A" ) ),
        param( wxS( "Saturation Current" ), wxS( "2.5A" ), {}, { wxS( "Isat" ), wxS( "Current - Saturation" ) } ),
        dcr( wxS( "45mΩ" ) ),
        param( wxS( "SRF" ), wxS( "40MHz" ), {}, { wxS( "Self Resonant Frequency" ) } ),
        param( wxS( "Shielding" ), wxS( "Shielded" ),
               { wxS( "Shielded" ), wxS( "Semi-shielded" ), wxS( "Unshielded" ) } ),
        param( wxS( "Core Material" ), wxS( "Ferrite" ),
               { wxS( "Ferrite" ), wxS( "Metal Composite" ), wxS( "Iron Powder" ), wxS( "Air Core" ) } ),
        param( wxS( "Inductor Type" ), wxS( "Power" ),
               { wxS( "Power" ), wxS( "RF" ), wxS( "Common Mode Choke" ), wxS( "Coupled" ) },
               { wxS( "Type" ) } ),
        operatingTemp(),
    } } );

    schema.push_back( { wxS( "Ferrite Bead" ), {
        param( wxS( "Impedance" ), wxS( "600Ω @ 100MHz" ), {}, { wxS( "Impedance @ Frequency" ) } ),
        tolerance( wxS( "±25%" ), { wxS( "±25%" ) } ),
        currentRating( wxS( "1A" ) ),
        dcr( wxS( "150mΩ" ) ),
        operatingTemp(),
    } } );

    schema.push_back( { wxS( "Diode" ), {
        param( wxS( "Diode Type" ), wxS( "Schottky" ),
               { wxS( "Rectifier" ), wxS( "Fast Recovery" ), wxS( "Schottky" ), wxS( "Switching" ),
                 wxS( "Zener" ), wxS( "TVS" ), wxS( "Bridge Rectifier" ) },
               { wxS( "Type" ) } ),
        when( wxS( "Diode Type" ), { wxS( "Rectifier" ), wxS( "Recovery" ), wxS( "Schottky" ), wxS( "Switching" ) },
              param( wxS( "Reverse Voltage" ), wxS( "40V" ), {}, { wxS( "Vr" ), wxS( "Voltage - DC Reverse (Vr) (Max)" ) } ) ),
        when( wxS( "Diode Type" ), { wxS( "Rectifier" ), wxS( "Recovery" ), wxS( "Schottky" ), wxS( "Switching" ) },
              param( wxS( "Forward Current" ), wxS( "1A" ), {}, { wxS( "If" ), wxS( "Current - Rectified" ) } ) ),
        when( wxS( "Diode Type" ), { wxS( "Rectifier" ), wxS( "Recovery" ), wxS( "Schottky" ), wxS( "Switching" ) },
              param( wxS( "Forward Voltage" ), wxS( "550mV @ 1A" ), {}, { wxS( "Vf" ) } ) ),
        when( wxS( "Diode Type" ), { wxS( "Rectifier" ), wxS( "Recovery" ), wxS( "Schottky" ), wxS( "Switching" ) },
              param( wxS( "Surge Current" ), wxS( "30A" ), {}, { wxS( "Ifsm" ) } ) ),
        when( wxS( "Diode Type" ), { wxS( "Recovery" ), wxS( "Switching" ) },
              param( wxS( "Reverse Recovery Time" ), wxS( "4ns" ), {}, { wxS( "trr" ) } ) ),
        when( wxS( "Diode Type" ), { wxS( "Zener" ) },
              param( wxS( "Zener Voltage" ), wxS( "5.1V" ), {}, { wxS( "Vz" ) } ) ),
        when( wxS( "Diode Type" ), { wxS( "Zener" ) },
              tolerance( wxS( "5%" ), { wxS( "1%" ), wxS( "2%" ), wxS( "5%" ) } ) ),
        when( wxS( "Diode Type" ), { wxS( "Zener" ) },
              param( wxS( "Zener Impedance" ), wxS( "85Ω" ), {}, { wxS( "Zzt" ) } ) ),
        powerRating( wxS( "500mW" ) ),
        param( wxS( "Reverse Leakage" ), wxS( "1µA @ 75V" ), {}, { wxS( "Ir" ) } ),
        when( wxS( "Diode Type" ), { wxS( "TVS" ) },
              param( wxS( "Standoff Voltage" ), wxS( "5V" ), {}, { wxS( "Vrwm" ), wxS( "Reverse Stand-Off Voltage (Vrwm)" ) } ) ),
        when( wxS( "Diode Type" ), { wxS( "TVS" ) },
              param( wxS( "Breakdown Voltage" ), wxS( "6.4V" ), {}, { wxS( "Vbr" ) } ) ),
        when( wxS( "Diode Type" ), { wxS( "TVS" ) },
              param( wxS( "Clamping Voltage" ), wxS( "9.2V" ), {}, { wxS( "Vc" ) } ) ),
        when( wxS( "Diode Type" ), { wxS( "TVS" ) },
              param( wxS( "Peak Pulse Power" ), wxS( "400W" ), {}, { wxS( "Ppp" ) } ) ),
        when( wxS( "Diode Type" ), { wxS( "TVS" ) },
              param( wxS( "Peak Pulse Current" ), wxS( "40A" ), {}, { wxS( "Ipp" ) } ) ),
        when( wxS( "Diode Type" ), { wxS( "TVS" ) },
              param( wxS( "Capacitance" ), wxS( "0.5pF" ), {}, { wxS( "Junction Capacitance" ) } ) ),
        when( wxS( "Diode Type" ), { wxS( "TVS" ) },
              param( wxS( "Directionality" ), wxS( "Unidirectional" ),
                     { wxS( "Unidirectional" ), wxS( "Bidirectional" ) } ) ),
        operatingTemp(),
    } } );

    schema.push_back( { wxS( "LED" ), {
        param( wxS( "Color" ), wxS( "Green" ),
               { wxS( "Red" ), wxS( "Orange" ), wxS( "Amber" ), wxS( "Yellow" ), wxS( "Green" ),
                 wxS( "Blue" ), wxS( "White" ), wxS( "Warm White" ), wxS( "RGB" ), wxS( "Infrared" ),
                 wxS( "Ultraviolet" ) },
               { wxS( "Emitted Color" ), wxS( "Colour" ) } ),
        param( wxS( "Forward Voltage" ), wxS( "2.1V" ), {}, { wxS( "Vf" ) } ),
        param( wxS( "Forward Current" ), wxS( "20mA" ), {}, { wxS( "If" ) } ),
        param( wxS( "Wavelength" ), wxS( "525nm" ), {}, { wxS( "Dominant Wavelength" ) } ),
        param( wxS( "Luminous Intensity" ), wxS( "100mcd" ) ),
        param( wxS( "Viewing Angle" ), wxS( "120°" ) ),
        operatingTemp(),
    } } );

    schema.push_back( { wxS( "Transistor" ), {
        param( wxS( "Transistor Type" ), wxS( "N-Channel MOSFET" ),
               { wxS( "NPN" ), wxS( "PNP" ), wxS( "N-Channel MOSFET" ), wxS( "P-Channel MOSFET" ),
                 wxS( "N-Channel JFET" ), wxS( "P-Channel JFET" ), wxS( "IGBT" ) },
               { wxS( "Type" ) } ),
        when( wxS( "Transistor Type" ), { wxS( "NPN" ), wxS( "PNP" ) },
              param( wxS( "Vceo" ), wxS( "40V" ), {}, { wxS( "Collector-Emitter Breakdown Voltage (Vceo)" ) } ) ),
        when( wxS( "Transistor Type" ), { wxS( "NPN" ), wxS( "PNP" ), wxS( "IGBT" ) },
              param( wxS( "Ic Max" ), wxS( "200mA" ), {}, { wxS( "Collector Current (Ic)" ) } ) ),
        when( wxS( "Transistor Type" ), { wxS( "NPN" ), wxS( "PNP" ) },
              param( wxS( "hFE" ), wxS( "100 @ 10mA" ), {}, { wxS( "DC Current Gain (hFE)" ) } ) ),
        when( wxS( "Transistor Type" ), { wxS( "NPN" ), wxS( "PNP" ) },
              param( wxS( "Vcbo" ), wxS( "60V" ) ) ),
        when( wxS( "Transistor Type" ), { wxS( "NPN" ), wxS( "PNP" ) },
              param( wxS( "Vebo" ), wxS( "6V" ) ) ),
        when( wxS( "Transistor Type" ), { wxS( "NPN" ), wxS( "PNP" ) },
              param( wxS( "fT" ), wxS( "300MHz" ), {}, { wxS( "Transition Frequency (fT)" ) } ) ),
        when( wxS( "Transistor Type" ), { wxS( "NPN" ), wxS( "PNP" ), wxS( "IGBT" ) },
              param( wxS( "Vce(sat)" ), wxS( "300mV @ 50mA" ) ) ),
        when( wxS( "Transistor Type" ), { wxS( "MOSFET" ), wxS( "JFET" ) },
              param( wxS( "Vds Max" ), wxS( "30V" ), {}, { wxS( "Drain Source Voltage (Vdss)" ), wxS( "Vdss" ) } ) ),
        when( wxS( "Transistor Type" ), { wxS( "MOSFET" ) },
              param( wxS( "Vgs Max" ), wxS( "±20V" ) ) ),
        when( wxS( "Transistor Type" ), { wxS( "MOSFET" ) },
              param( wxS( "Id Max" ), wxS( "5A" ), {}, { wxS( "Continuous Drain Current (Id)" ) } ) ),
        when( wxS( "Transistor Type" ), { wxS( "MOSFET" ) },
              param( wxS( "Rds(on)" ), wxS( "30mΩ @ 4.5V" ), {}, { wxS( "RDS(on)" ), wxS( "Drain Source On Resistance (RDS(on)@Vgs,Id)" ) } ) ),
        when( wxS( "Transistor Type" ), { wxS( "MOSFET" ) },
              param( wxS( "Vgs(th)" ), wxS( "1.5V" ), {}, { wxS( "Gate Threshold Voltage (Vgs(th)@Id)" ) } ) ),
        when( wxS( "Transistor Type" ), { wxS( "MOSFET" ) },
              param( wxS( "Gate Charge" ), wxS( "10nC" ), {}, { wxS( "Qg" ), wxS( "Total Gate Charge (Qg@Vgs)" ) } ) ),
        when( wxS( "Transistor Type" ), { wxS( "MOSFET" ) },
              param( wxS( "Input Capacitance" ), wxS( "650pF" ), {}, { wxS( "Ciss" ) } ) ),
        when( wxS( "Transistor Type" ), { wxS( "JFET" ) },
              param( wxS( "Idss" ), wxS( "10mA" ) ) ),
        when( wxS( "Transistor Type" ), { wxS( "JFET" ) },
              param( wxS( "Vgs(off)" ), wxS( "-2V" ) ) ),
        when( wxS( "Transistor Type" ), { wxS( "IGBT" ) },
              param( wxS( "Vces" ), wxS( "650V" ) ) ),
        powerRating( wxS( "300mW" ) ),
        operatingTemp(),
    } } );

    schema.push_back( { wxS( "Crystal / Oscillator" ), {
        param( wxS( "Frequency Type" ), wxS( "Crystal" ),
               { wxS( "Crystal" ), wxS( "Ceramic Resonator" ), wxS( "Oscillator (XO)" ), wxS( "TCXO" ),
                 wxS( "VCXO" ), wxS( "MEMS Oscillator" ) },
               { wxS( "Type" ) } ),
        param( wxS( "Frequency Tolerance" ), wxS( "±20ppm" ) ),
        param( wxS( "Frequency Stability" ), wxS( "±20ppm" ) ),
        when( wxS( "Frequency Type" ), { wxS( "Crystal" ), wxS( "Resonator" ) },
              param( wxS( "Load Capacitance" ), wxS( "12pF" ), {}, { wxS( "CL" ) } ) ),
        when( wxS( "Frequency Type" ), { wxS( "Crystal" ), wxS( "Resonator" ) }, esr( wxS( "60Ω" ) ) ),
        when( wxS( "Frequency Type" ), { wxS( "XO" ), wxS( "Oscillator" ) },
              param( wxS( "Supply Voltage" ), wxS( "3.3V" ) ) ),
        when( wxS( "Frequency Type" ), { wxS( "XO" ), wxS( "Oscillator" ) },
              param( wxS( "Output Type" ), wxS( "CMOS" ),
                     { wxS( "CMOS" ), wxS( "Clipped Sine" ), wxS( "HCSL" ), wxS( "LVDS" ), wxS( "LVPECL" ) } ) ),
        operatingTemp(),
    } } );

    schema.push_back( { wxS( "Fuse" ), {
        param( wxS( "Fuse Type" ), wxS( "Fast Blow" ),
               { wxS( "Fast Blow" ), wxS( "Slow Blow" ), wxS( "Resettable (PTC)" ), wxS( "Thermal" ) },
               { wxS( "Type" ) } ),
        when( wxS( "Fuse Type" ), { wxS( "Blow" ), wxS( "Thermal" ) }, currentRating( wxS( "1A" ) ) ),
        when( wxS( "Fuse Type" ), { wxS( "PTC" ), wxS( "Resettable" ) },
              param( wxS( "Hold Current" ), wxS( "500mA" ), {}, { wxS( "Current - Hold (Ih) (Max)" ) } ) ),
        when( wxS( "Fuse Type" ), { wxS( "PTC" ), wxS( "Resettable" ) },
              param( wxS( "Trip Current" ), wxS( "1A" ), {}, { wxS( "Current - Trip (It)" ) } ) ),
        voltageRating( wxS( "32V" ) ),
        when( wxS( "Fuse Type" ), { wxS( "Blow" ) }, param( wxS( "Breaking Capacity" ), wxS( "50A" ) ) ),
        operatingTemp(),
    } } );

    schema.push_back( { wxS( "Connector" ), {
        param( wxS( "Pitch" ), wxS( "2.54mm" ),
               { wxS( "1.0mm" ), wxS( "1.25mm" ), wxS( "1.27mm" ), wxS( "1.5mm" ), wxS( "2.0mm" ),
                 wxS( "2.5mm" ), wxS( "2.54mm" ), wxS( "3.5mm" ), wxS( "3.81mm" ), wxS( "5.0mm" ),
                 wxS( "5.08mm" ) } ),
        currentRating( wxS( "3A" ) ),
        voltageRating( wxS( "250V" ) ),
        param( wxS( "Orientation" ), wxS( "Vertical" ), { wxS( "Vertical" ), wxS( "Right Angle" ) } ),
        param( wxS( "Gender" ), wxS( "Header" ), { wxS( "Header (Male)" ), wxS( "Receptacle (Female)" ) } ),
        operatingTemp(),
    } } );

    schema.push_back( { wxS( "Switch" ), {
        param( wxS( "Switch Type" ), wxS( "Tactile" ),
               { wxS( "Tactile" ), wxS( "Push Button" ), wxS( "Slide" ), wxS( "Toggle" ), wxS( "Rocker" ),
                 wxS( "DIP" ), wxS( "Rotary" ) },
               { wxS( "Type" ) } ),
        param( wxS( "Contact Form" ), wxS( "SPST-NO" ), CONTACT_FORMS, { wxS( "Circuit" ) } ),
        currentRating( wxS( "50mA" ) ),
        voltageRating( wxS( "12V" ) ),
        when( wxS( "Switch Type" ), { wxS( "Tactile" ), wxS( "Push" ) },
              param( wxS( "Actuation Force" ), wxS( "160gf" ), {}, { wxS( "Operating Force" ) } ) ),
        operatingTemp(),
    } } );

    schema.push_back( { wxS( "Relay" ), {
        param( wxS( "Coil Voltage" ), wxS( "5V" ) ),
        param( wxS( "Coil Resistance" ), wxS( "125Ω" ) ),
        param( wxS( "Contact Form" ), wxS( "SPDT" ), CONTACT_FORMS, { wxS( "Circuit" ) } ),
        param( wxS( "Contact Current" ), wxS( "10A" ), {}, { wxS( "Contact Rating" ) } ),
        param( wxS( "Contact Voltage" ), wxS( "250VAC" ) ),
        operatingTemp(),
    } } );

    schema.push_back( { wxS( "Transformer" ), {
        param( wxS( "Turns Ratio" ), wxS( "1:1" ) ),
        param( wxS( "Primary Inductance" ), wxS( "1mH" ) ),
        powerRating( wxS( "1W" ) ),
        param( wxS( "Isolation Voltage" ), wxS( "1500Vrms" ) ),
        dcr( wxS( "1Ω" ) ),
        operatingTemp(),
    } } );

    schema.push_back( { wxS( "Battery" ), {
        param( wxS( "Chemistry" ), wxS( "Li-ion" ),
               { wxS( "Li-ion" ), wxS( "LiPo" ), wxS( "LiFePO4" ), wxS( "Lithium (Coin)" ), wxS( "Alkaline" ),
                 wxS( "NiMH" ) } ),
        param( wxS( "Nominal Voltage" ), wxS( "3.7V" ), {}, { wxS( "Voltage" ) } ),
        param( wxS( "Capacity" ), wxS( "1000mAh" ) ),
        operatingTemp(),
    } } );

    // An IC's parameters depend on what it is: an op amp's gain-bandwidth, an ADC's input range, a
    // regulator's dropout, ...  The conditions match words in the IC Type, so "Amp" covers op,
    // instrumentation and audio amplifiers alike.
    const CHOICES OPAMP = { wxS( "Op Amp" ), wxS( "Instrumentation" ) };
    const CHOICES ANALOG_IN = { wxS( "Op Amp" ), wxS( "Instrumentation" ), wxS( "Comparator" ) };
    const CHOICES SAMPLES = { wxS( "ADC" ), wxS( "Codec" ) };
    const CHOICES DRIVES = { wxS( "DAC" ), wxS( "Codec" ) };
    const CHOICES CONVERTER = { wxS( "ADC" ), wxS( "DAC" ), wxS( "Codec" ) };
    const CHOICES REGULATOR = { wxS( "Regulator" ) };

    schema.push_back( { wxS( "IC" ), {
        param( wxS( "IC Type" ), wxS( "Op Amp" ),
               { wxS( "Op Amp" ), wxS( "Instrumentation Amp" ), wxS( "Comparator" ), wxS( "Audio Amplifier" ),
                 wxS( "ADC" ), wxS( "DAC" ), wxS( "Audio Codec" ), wxS( "Linear Regulator" ),
                 wxS( "Switching Regulator" ), wxS( "Voltage Reference" ), wxS( "Microcontroller" ),
                 wxS( "Memory" ), wxS( "Interface" ), wxS( "Logic" ), wxS( "Gate Driver" ), wxS( "Sensor" ) } ),
        param( wxS( "Supply Voltage" ), wxS( "1.8V ~ 5.5V" ), {}, { wxS( "Voltage - Supply" ), wxS( "Input Voltage" ) } ),
        when( wxS( "IC Type" ), ANALOG_IN, param( wxS( "Dual Supply Voltage" ), wxS( "±1.5V ~ ±16V" ) ) ),
        // An amplifier's supply current is given per amplifier, as datasheets of the single, dual
        // and quad versions do; LCSC's whole-package figure is divided by the channel count
        unless( wxS( "IC Type" ), ANALOG_IN,
                param( wxS( "Supply Current" ), wxS( "1mA" ), {}, { wxS( "Quiescent Current" ), wxS( "Iq" ) } ) ),
        when( wxS( "IC Type" ), OPAMP, param( wxS( "Supply Current per Amp" ), wxS( "350µA" ) ) ),
        when( wxS( "IC Type" ), { wxS( "Comparator" ) }, param( wxS( "Supply Current per Comparator" ), wxS( "400µA" ) ) ),
        when( wxS( "IC Type" ), { wxS( "Microcontroller" ), wxS( "Memory" ), wxS( "Regulator" ), wxS( "ADC" ),
                                     wxS( "DAC" ), wxS( "Codec" ) },
              param( wxS( "Standby Current" ), wxS( "1µA" ), {}, { wxS( "Shutdown Current" ), wxS( "Sleep Current" ) } ) ),
        param( wxS( "Power Consumption" ), wxS( "10mW" ) ),
        when( wxS( "IC Type" ), { wxS( "Amp" ), wxS( "Comparator" ), wxS( "ADC" ), wxS( "DAC" ), wxS( "Codec" ) },
              param( wxS( "Channels" ), wxS( "2" ) ) ),

        // Amplifiers and comparators
        when( wxS( "IC Type" ), OPAMP,
              param( wxS( "Gain Bandwidth Product" ), wxS( "10MHz" ), {},
                     { wxS( "Gain Bandwidth" ), wxS( "GBW" ), wxS( "GBP" ) } ) ),
        when( wxS( "IC Type" ), OPAMP, param( wxS( "Slew Rate" ), wxS( "10V/µs" ) ) ),
        when( wxS( "IC Type" ), OPAMP, param( wxS( "Open-Loop Gain" ), wxS( "100dB" ), {}, { wxS( "Avol" ), wxS( "AOL" ) } ) ),
        when( wxS( "IC Type" ), OPAMP,
              param( wxS( "Minimum Stable Gain" ), wxS( "1 (unity-gain stable)" ) ) ),
        when( wxS( "IC Type" ), OPAMP,
              param( wxS( "Capacitive Load Drive" ), wxS( "1nF @ unity gain" ), {}, { wxS( "Capacitive Load" ) } ) ),
        when( wxS( "IC Type" ), ANALOG_IN, param( wxS( "Input Offset Voltage" ), wxS( "1mV" ), {}, { wxS( "Vos" ) } ) ),
        when( wxS( "IC Type" ), ANALOG_IN, param( wxS( "Input Bias Current" ), wxS( "10pA" ), {}, { wxS( "Ib" ) } ) ),
        when( wxS( "IC Type" ), OPAMP,
              param( wxS( "Input Voltage Noise" ), wxS( "10nV/√Hz @ 1kHz" ), {}, { wxS( "Input Noise" ), wxS( "en" ) } ) ),
        when( wxS( "IC Type" ), OPAMP,
              param( wxS( "Input Current Noise" ), wxS( "0.5pA/√Hz @ 1kHz" ), {}, { wxS( "in" ) } ) ),
        when( wxS( "IC Type" ), OPAMP, param( wxS( "0.1Hz ~ 10Hz Noise" ), wxS( "0.5µVpp" ) ) ),
        when( wxS( "IC Type" ), OPAMP, param( wxS( "THD+N" ), wxS( "0.0001% @ 1kHz" ) ) ),
        when( wxS( "IC Type" ), OPAMP, param( wxS( "CMRR" ), wxS( "90dB" ) ) ),
        when( wxS( "IC Type" ), OPAMP, param( wxS( "PSRR" ), wxS( "100dB" ) ) ),
        when( wxS( "IC Type" ), ANALOG_IN,
              param( wxS( "Rail-to-Rail" ), wxS( "Input/Output" ),
                     { wxS( "Input/Output" ), wxS( "Output" ), wxS( "Input" ), wxS( "No" ) } ) ),
        when( wxS( "IC Type" ), ANALOG_IN, param( wxS( "Input Common-Mode Range" ), wxS( "V- ~ V+ -1.5V" ), {}, { wxS( "Vcm" ) } ) ),

        // How close the output gets to each rail
        when( wxS( "IC Type" ), OPAMP, param( wxS( "Output Swing from V+" ), wxS( "1.5V @ 2kΩ" ) ) ),
        when( wxS( "IC Type" ), OPAMP, param( wxS( "Output Swing from V-" ), wxS( "5mV @ 2kΩ" ) ) ),
        when( wxS( "IC Type" ), { wxS( "Op Amp" ), wxS( "Instrumentation" ), wxS( "Regulator" ), wxS( "Reference" ) },
              param( wxS( "Output Current" ), wxS( "40mA" ) ) ),
        when( wxS( "IC Type" ), { wxS( "Op Amp" ), wxS( "Instrumentation" ), wxS( "DAC" ), wxS( "Codec" ) },
              param( wxS( "Minimum Load" ), wxS( "2kΩ" ), {}, { wxS( "Load Resistance" ) } ) ),
        when( wxS( "IC Type" ), { wxS( "Comparator" ) },
              param( wxS( "Propagation Delay" ), wxS( "300ns" ), {}, { wxS( "tpd" ) } ) ),
        when( wxS( "IC Type" ), { wxS( "Comparator" ) },
              param( wxS( "Output Type" ), wxS( "Open Drain" ),
                     { wxS( "Push-Pull" ), wxS( "Open Drain" ), wxS( "Open Collector" ) } ) ),

        // Converters
        when( wxS( "IC Type" ), CONVERTER, param( wxS( "Resolution" ), wxS( "16-bit" ) ) ),
        when( wxS( "IC Type" ), CONVERTER, param( wxS( "Sample Rate" ), wxS( "860SPS" ) ) ),
        when( wxS( "IC Type" ), { wxS( "ADC" ) },
              param( wxS( "Architecture" ), wxS( "Sigma-Delta" ),
                     { wxS( "SAR" ), wxS( "Sigma-Delta" ), wxS( "Pipeline" ), wxS( "Flash" ) } ) ),
        when( wxS( "IC Type" ), SAMPLES, param( wxS( "Input Range" ), wxS( "±2.048V" ), {}, { wxS( "Full Scale Input" ) } ) ),
        when( wxS( "IC Type" ), SAMPLES,
              param( wxS( "Input Type" ), wxS( "Differential" ),
                     { wxS( "Single-Ended" ), wxS( "Differential" ), wxS( "Pseudo-Differential" ) } ) ),
        when( wxS( "IC Type" ), SAMPLES, param( wxS( "Input Impedance" ), wxS( "10kΩ" ) ) ),
        when( wxS( "IC Type" ), DRIVES, param( wxS( "Output Range" ), wxS( "0V ~ VDD" ), {}, { wxS( "Full Scale Output" ) } ) ),
        when( wxS( "IC Type" ), { wxS( "DAC" ) },
              param( wxS( "Output Type" ), wxS( "Voltage, Buffered" ),
                     { wxS( "Voltage, Buffered" ), wxS( "Voltage, Unbuffered" ), wxS( "Current" ),
                       wxS( "Line Out" ) } ) ),
        when( wxS( "IC Type" ), { wxS( "DAC" ) }, param( wxS( "Settling Time" ), wxS( "6µs" ) ) ),
        when( wxS( "IC Type" ), { wxS( "ADC" ), wxS( "DAC" ) },
              param( wxS( "Vref" ), wxS( "Internal 2.048V" ), {}, { wxS( "Voltage Reference" ) } ) ),
        when( wxS( "IC Type" ), { wxS( "ADC" ), wxS( "DAC" ) }, param( wxS( "INL" ), wxS( "±1LSB" ) ) ),
        when( wxS( "IC Type" ), { wxS( "ADC" ), wxS( "DAC" ), wxS( "Codec" ), wxS( "Audio" ) },
              param( wxS( "SNR" ), wxS( "100dB" ), {}, { wxS( "Signal-to-Noise Ratio" ) } ) ),
        when( wxS( "IC Type" ), { wxS( "Codec" ), wxS( "Audio" ), wxS( "DAC" ) },
              param( wxS( "Dynamic Range" ), wxS( "112dB" ) ) ),
        when( wxS( "IC Type" ), { wxS( "Codec" ), wxS( "Audio" ), wxS( "DAC" ) },
              param( wxS( "THD+N" ), wxS( "-93dB" ) ) ),
        when( wxS( "IC Type" ), { wxS( "ADC" ), wxS( "DAC" ), wxS( "Codec" ), wxS( "Memory" ), wxS( "Interface" ) },
              param( wxS( "Interface" ), wxS( "I2C" ),
                     { wxS( "I2C" ), wxS( "SPI" ), wxS( "I2S" ), wxS( "TDM" ), wxS( "Parallel" ), wxS( "UART" ),
                       wxS( "USB" ) } ) ),

        // Audio amplifiers
        when( wxS( "IC Type" ), { wxS( "Audio Amp" ) }, param( wxS( "Output Power" ), wxS( "3W @ 4Ω" ) ) ),
        when( wxS( "IC Type" ), { wxS( "Audio Amp" ) }, param( wxS( "Load Impedance" ), wxS( "4Ω ~ 8Ω" ) ) ),
        when( wxS( "IC Type" ), { wxS( "Audio Amp" ) },
              param( wxS( "Amplifier Class" ), wxS( "Class D" ),
                     { wxS( "Class A" ), wxS( "Class AB" ), wxS( "Class D" ), wxS( "Class G" ), wxS( "Class H" ) } ) ),

        // Regulators and references
        when( wxS( "IC Type" ), { wxS( "Regulator" ), wxS( "Reference" ) },
              param( wxS( "Output Voltage" ), wxS( "3.3V" ), {}, { wxS( "Vout" ) } ) ),
        when( wxS( "IC Type" ), REGULATOR,
              param( wxS( "Output Type" ), wxS( "Fixed" ), { wxS( "Fixed" ), wxS( "Adjustable" ) } ) ),
        when( wxS( "IC Type" ), { wxS( "Linear" ) }, param( wxS( "Dropout Voltage" ), wxS( "250mV @ 500mA" ) ) ),
        when( wxS( "IC Type" ), { wxS( "Linear" ), wxS( "Audio Amp" ) },
              param( wxS( "PSRR" ), wxS( "70dB @ 1kHz" ) ) ),
        when( wxS( "IC Type" ), { wxS( "Linear" ), wxS( "Reference" ) },
              param( wxS( "Output Noise" ), wxS( "30µVrms" ) ) ),
        when( wxS( "IC Type" ), { wxS( "Switching" ) },
              param( wxS( "Topology" ), wxS( "Buck" ),
                     { wxS( "Buck" ), wxS( "Boost" ), wxS( "Buck-Boost" ), wxS( "Inverting" ), wxS( "SEPIC" ),
                       wxS( "Flyback" ), wxS( "Charge Pump" ) } ) ),
        when( wxS( "IC Type" ), { wxS( "Switching" ) },
              param( wxS( "Switching Frequency" ), wxS( "500kHz" ), {}, { wxS( "Frequency - Switching" ) } ) ),
        when( wxS( "IC Type" ), { wxS( "Reference" ) }, param( wxS( "Initial Accuracy" ), wxS( "±0.1%" ) ) ),
        when( wxS( "IC Type" ), { wxS( "Reference" ) },
              param( wxS( "Temperature Coefficient" ), wxS( "10ppm/°C" ) ) ),

        // Processors and memory
        when( wxS( "IC Type" ), { wxS( "Microcontroller" ) }, param( wxS( "Core" ), wxS( "ARM Cortex-M4" ) ) ),
        when( wxS( "IC Type" ), { wxS( "Microcontroller" ) }, param( wxS( "Clock Speed" ), wxS( "72MHz" ) ) ),
        when( wxS( "IC Type" ), { wxS( "Microcontroller" ) }, param( wxS( "Flash" ), wxS( "64KB" ) ) ),
        when( wxS( "IC Type" ), { wxS( "Microcontroller" ) }, param( wxS( "RAM" ), wxS( "20KB" ) ) ),
        when( wxS( "IC Type" ), { wxS( "Microcontroller" ) }, param( wxS( "I/O Count" ), wxS( "37" ) ) ),
        when( wxS( "IC Type" ), { wxS( "Microcontroller" ) }, param( wxS( "ADC" ), wxS( "12-bit" ) ) ),
        when( wxS( "IC Type" ), { wxS( "Memory" ) }, param( wxS( "Memory Size" ), wxS( "128Mbit" ) ) ),
        when( wxS( "IC Type" ), { wxS( "Memory" ), wxS( "Interface" ) },
              param( wxS( "Data Rate" ), wxS( "133MHz" ), {}, { wxS( "Clock Frequency" ) } ) ),
        operatingTemp(),
    } } );

    // Sourcing information is relevant to every part
    for( PART_CLASS_DEF& partClass : schema )
    {
        partClass.m_Params.push_back( param( wxS( "Manufacturer" ), wxS( "Murata" ), {},
                                             { wxS( "MFR" ), wxS( "BOM_Manufacturer" ) } ) );
        partClass.m_Params.push_back( param( wxS( "Manufacturer Part" ), wxS( "GRM155R71C104KA88D" ), {},
                                             { wxS( "MPN" ), wxS( "Manufacturer Part Number" ),
                                               wxS( "BOM_Manufacturer Part" ), wxS( "Mfr. Part #" ) } ) );
    }

    return schema;
}


const std::vector<PART_CLASS_DEF>& schema()
{
    static const std::vector<PART_CLASS_DEF> s_schema = buildSchema();
    return s_schema;
}


const PART_CLASS_DEF* classNamed( const wxString& aName )
{
    for( const PART_CLASS_DEF& partClass : schema() )
    {
        if( partClass.m_Name == aName )
            return &partClass;
    }

    return nullptr;
}


bool namesParam( const PART_PARAM_DEF& aParam, const wxString& aFieldName )
{
    if( aFieldName.CmpNoCase( aParam.m_Name ) == 0 )
        return true;

    for( const wxString& alias : aParam.m_Aliases )
    {
        if( aFieldName.CmpNoCase( alias ) == 0 )
            return true;
    }

    return false;
}


wxString paramText( const SCH_SYMBOL& aSymbol, const PART_PARAM_DEF& aParam )
{
    const SCH_FIELD* field = FindPartParamField( aSymbol, aParam );

    if( !field )
        return wxEmptyString;

    SCHEMATIC* schematic = aSymbol.Schematic();

    if( schematic && !schematic->GetCurrentVariant().IsEmpty() )
        return field->GetText( &schematic->CurrentSheet(), schematic->GetCurrentVariant() );

    return field->GetText();
}


/// @return true when \a aParam's condition holds on \a aSymbol, or it has none
bool conditionHolds( const SCH_SYMBOL& aSymbol, const PART_CLASS_DEF& aClass, const PART_PARAM_DEF& aParam )
{
    if( aParam.m_DependsOn.IsEmpty() )
        return true;

    wxString value;

    for( const PART_PARAM_DEF& other : aClass.m_Params )
    {
        if( other.m_Name == aParam.m_DependsOn && other.m_DependsOn.IsEmpty() )
        {
            value = paramText( aSymbol, other ).Lower();
            break;
        }
    }

    bool matched = false;

    for( const wxString& keyword : aParam.m_WhenAnyOf )
    {
        if( !value.IsEmpty() && value.Contains( keyword.Lower() ) )
            matched = true;
    }

    return matched != aParam.m_Unless;
}

} // namespace


// --- Classification -----------------------------------------------------------------------------

const PART_CLASS_DEF* FindPartClass( const wxString& aName )
{
    return classNamed( aName );
}


const PART_CLASS_DEF* ClassifyPart( const SCH_SYMBOL& aSymbol )
{
    if( aSymbol.IsPower() )
        return nullptr;

    wxString ref;

    if( SCHEMATIC* schematic = aSymbol.Schematic() )
        ref = aSymbol.GetRef( &schematic->CurrentSheet(), false );

    wxString prefix = UTIL::GetRefDesPrefix( ref.IsEmpty() ? aSymbol.GetPrefix() : ref ).Upper();
    prefix.Replace( wxS( "?" ), wxEmptyString );

    const wxString libName = aSymbol.GetLibId().GetLibItemName().wx_str().Upper();

    // Reference designator prefixes as used by IEEE 315 / KiCad's libraries, plus common variants
    static const std::map<wxString, wxString> classByPrefix = {
        { wxS( "R" ), wxS( "Resistor" ) },          { wxS( "RN" ), wxS( "Resistor" ) },
        { wxS( "RV" ), wxS( "Resistor" ) },         { wxS( "VR" ), wxS( "Resistor" ) },
        { wxS( "POT" ), wxS( "Resistor" ) },        { wxS( "RT" ), wxS( "Resistor" ) },
        { wxS( "C" ), wxS( "Capacitor" ) },         { wxS( "CP" ), wxS( "Capacitor" ) },
        { wxS( "CN" ), wxS( "Capacitor" ) },        { wxS( "VC" ), wxS( "Capacitor" ) },
        { wxS( "L" ), wxS( "Inductor" ) },
        { wxS( "FB" ), wxS( "Ferrite Bead" ) },     { wxS( "FL" ), wxS( "Ferrite Bead" ) },
        { wxS( "D" ), wxS( "Diode" ) },             { wxS( "CR" ), wxS( "Diode" ) },
        { wxS( "TVS" ), wxS( "Diode" ) },           { wxS( "ZD" ), wxS( "Diode" ) },
        { wxS( "LED" ), wxS( "LED" ) },             { wxS( "DS" ), wxS( "LED" ) },
        { wxS( "Q" ), wxS( "Transistor" ) },
        { wxS( "Y" ), wxS( "Crystal / Oscillator" ) },
        { wxS( "X" ), wxS( "Crystal / Oscillator" ) },
        { wxS( "XTAL" ), wxS( "Crystal / Oscillator" ) },
        { wxS( "OSC" ), wxS( "Crystal / Oscillator" ) },
        { wxS( "F" ), wxS( "Fuse" ) },
        { wxS( "J" ), wxS( "Connector" ) },         { wxS( "P" ), wxS( "Connector" ) },
        { wxS( "CON" ), wxS( "Connector" ) },       { wxS( "USB" ), wxS( "Connector" ) },
        { wxS( "SW" ), wxS( "Switch" ) },           { wxS( "S" ), wxS( "Switch" ) },
        { wxS( "K" ), wxS( "Relay" ) },             { wxS( "RL" ), wxS( "Relay" ) },
        { wxS( "RLY" ), wxS( "Relay" ) },
        { wxS( "T" ), wxS( "Transformer" ) },       { wxS( "TR" ), wxS( "Transformer" ) },
        { wxS( "BT" ), wxS( "Battery" ) },          { wxS( "BAT" ), wxS( "Battery" ) },
        { wxS( "U" ), wxS( "IC" ) },                { wxS( "IC" ), wxS( "IC" ) },
        { wxS( "A" ), wxS( "IC" ) },
    };

    auto it = classByPrefix.find( prefix );

    if( it == classByPrefix.end() )
        return nullptr;

    wxString className = it->second;

    // LEDs and ferrite beads carry the diode and inductor prefixes in most libraries
    if( className == wxS( "Diode" ) && libName.Contains( wxS( "LED" ) ) )
        className = wxS( "LED" );
    else if( className == wxS( "Inductor" )
             && ( libName.Contains( wxS( "FERRITE" ) ) || libName.Contains( wxS( "BEAD" ) ) ) )
        className = wxS( "Ferrite Bead" );

    return classNamed( className );
}


const PART_PARAM_DEF* FindPartParamDef( const wxString& aName )
{
    for( const PART_CLASS_DEF& partClass : schema() )
    {
        for( const PART_PARAM_DEF& param : partClass.m_Params )
        {
            if( param.m_Name.CmpNoCase( aName ) == 0 )
                return &param;
        }
    }

    return nullptr;
}


std::vector<const PART_PARAM_DEF*> ApplicablePartParams( const SCH_SYMBOL& aSymbol, const PART_CLASS_DEF& aClass )
{
    std::vector<const PART_PARAM_DEF*> params;

    auto listed = [&]( const wxString& aName )
    {
        return std::ranges::any_of( params,
                                    [&]( const PART_PARAM_DEF* aParam )
                                    {
                                        return aParam->m_Name.CmpNoCase( aName ) == 0;
                                    } );
    };

    // A parameter defined more than once (a capacitor's dielectric is ceramic or film) takes the
    // first definition whose condition holds
    for( const PART_PARAM_DEF& param : aClass.m_Params )
    {
        if( !listed( param.m_Name ) && conditionHolds( aSymbol, aClass, param ) )
            params.push_back( &param );
    }

    // A value entered before the type changed stays visible, so it can be seen and cleared
    for( const PART_PARAM_DEF& param : aClass.m_Params )
    {
        if( !listed( param.m_Name ) && !paramText( aSymbol, param ).IsEmpty() )
            params.push_back( &param );
    }

    // Keep the schema's order
    std::ranges::sort( params,
                       []( const PART_PARAM_DEF* a, const PART_PARAM_DEF* b )
                       {
                           return a < b;
                       } );

    return params;
}


// --- Fields -------------------------------------------------------------------------------------

const SCH_FIELD* FindPartParamField( const SCH_SYMBOL& aSymbol, const PART_PARAM_DEF& aParam )
{
    // The parameter's own name wins over its aliases
    for( const SCH_FIELD& field : aSymbol.GetFields() )
    {
        if( !field.IsMandatory() && field.GetName().CmpNoCase( aParam.m_Name ) == 0 )
            return &field;
    }

    for( const SCH_FIELD& field : aSymbol.GetFields() )
    {
        if( !field.IsMandatory() && namesParam( aParam, field.GetName() ) )
            return &field;
    }

    return nullptr;
}


SCH_FIELD* FindPartParamField( SCH_SYMBOL& aSymbol, const PART_PARAM_DEF& aParam )
{
    return const_cast<SCH_FIELD*>( FindPartParamField( static_cast<const SCH_SYMBOL&>( aSymbol ), aParam ) );
}


bool IsPartParamFieldName( const PART_CLASS_DEF& aClass, const wxString& aFieldName )
{
    return std::ranges::any_of( aClass.m_Params,
                                [&]( const PART_PARAM_DEF& aParam )
                                {
                                    return namesParam( aParam, aFieldName );
                                } );
}


void SetPartParamFieldShown( SCH_SYMBOL& aSymbol, SCH_FIELD& aField, bool aShow )
{
    aField.SetVisible( aShow );

    if( !aShow )
        return;

    std::vector<const SCH_FIELD*> visible;

    for( const SCH_FIELD& field : aSymbol.GetFields() )
    {
        if( &field != &aField && field.IsVisible() && !field.GetText().IsEmpty() )
            visible.push_back( &field );
    }

    // Keep a position the user chose, unless it collides with another field or was never set
    const BOX2I body = aSymbol.GetBodyBoundingBox();
    const int   reach = std::max( body.GetWidth(), body.GetHeight() ) + schIUScale.mmToIU( 10 );
    bool        replace = ( aField.GetPosition() - body.GetCenter() ).EuclideanNorm() > reach;

    for( const SCH_FIELD* other : visible )
    {
        if( other->GetBoundingBox().Intersects( aField.GetBoundingBox() ) )
            replace = true;
    }

    if( !replace )
        return;

    // Stack below the lowest visible field, aligned with it
    const SCH_FIELD* anchor = aSymbol.GetField( FIELD_T::VALUE );

    for( const SCH_FIELD* other : visible )
    {
        if( !anchor || !anchor->IsVisible() || other->GetPosition().y > anchor->GetPosition().y )
            anchor = other;
    }

    if( !anchor )
        return;

    aField.SetTextSize( anchor->GetTextSize() );
    aField.SetTextAngle( anchor->GetTextAngle() );
    aField.SetHorizJustify( anchor->GetHorizJustify() );
    aField.SetVertJustify( anchor->GetVertJustify() );

    // One line pitch: twice the text height (100 mils for the default 50 mil text)
    aField.SetPosition( anchor->GetPosition() + VECTOR2I( 0, anchor->GetTextHeight() * 2 ) );
}


// --- Properties panel entries -------------------------------------------------------------------

static const wxString PART_TYPE_PROP = _HKI( "Part Type" );


const wxString& PartTypePropertyName()
{
    return PART_TYPE_PROP;
}


class SCH_SYMBOL_PART_PARAM_PROPERTY : public PROPERTY_BASE
{
public:
    explicit SCH_SYMBOL_PART_PARAM_PROPERTY( const PART_PARAM_DEF& aParam ) :
            PROPERTY_BASE( aParam.m_Name ),
            m_param( aParam )
    {
        SetGroup( PART_PARAMS_GROUP );
    }

    const PART_PARAM_DEF& Param() const { return m_param; }

    size_t OwnerHash() const override { return TYPE_HASH( SCH_SYMBOL ); }
    size_t BaseHash() const override { return TYPE_HASH( SCH_SYMBOL ); }
    size_t TypeHash() const override { return TYPE_HASH( wxString ); }

protected:
    void setter( void* aObject, wxAny& aValue ) override
    {
        wxString value;

        if( !aValue.GetAs( &value ) )
            return;

        value.Trim( true ).Trim( false );

        SCH_SYMBOL*           symbol = reinterpret_cast<SCH_SYMBOL*>( aObject );
        SCH_FIELD*            field = FindPartParamField( *symbol, m_param );
        SCHEMATIC*            schematic = symbol->Schematic();
        wxString              variant = schematic ? schematic->GetCurrentVariant() : wxString();
        const SCH_SHEET_PATH* sheetPath = schematic ? &schematic->CurrentSheet() : nullptr;

        // Clearing a parameter removes its field, unless a design variant overrides it
        if( value.IsEmpty() && variant.IsEmpty() )
        {
            if( field )
                symbol->RemoveField( field );

            return;
        }

        if( !field )
        {
            if( value.IsEmpty() )
                return;

            SCH_FIELD newField( symbol, FIELD_T::USER, m_param.m_Name );
            newField.SetVisible( false );

            if( const SCH_FIELD* valueField = symbol->GetField( FIELD_T::VALUE ) )
            {
                newField.SetPosition( valueField->GetPosition() );
                newField.SetTextSize( valueField->GetTextSize() );
                newField.SetTextAngle( valueField->GetTextAngle() );
            }

            field = symbol->AddField( newField );
        }

        if( sheetPath && !variant.IsEmpty() )
            field->SetText( value, sheetPath, variant );
        else
            field->SetText( value );
    }

    wxAny getter( const void* aObject ) const override
    {
        return wxAny( paramText( *reinterpret_cast<const SCH_SYMBOL*>( aObject ), m_param ) );
    }

private:
    const PART_PARAM_DEF& m_param;
};


class SCH_SYMBOL_PART_TYPE_PROPERTY : public PROPERTY_BASE
{
public:
    SCH_SYMBOL_PART_TYPE_PROPERTY() :
            PROPERTY_BASE( PART_TYPE_PROP )
    {
        SetGroup( PART_PARAMS_GROUP );
    }

    size_t OwnerHash() const override { return TYPE_HASH( SCH_SYMBOL ); }
    size_t BaseHash() const override { return TYPE_HASH( SCH_SYMBOL ); }
    size_t TypeHash() const override { return TYPE_HASH( wxString ); }

    bool Writeable( INSPECTABLE* aObject ) const override { return false; }

protected:
    void setter( void* aObject, wxAny& aValue ) override {}

    wxAny getter( const void* aObject ) const override
    {
        const PART_CLASS_DEF* partClass = ClassifyPart( *reinterpret_cast<const SCH_SYMBOL*>( aObject ) );
        return wxAny( partClass ? wxGetTranslation( partClass->m_Name ) : wxString() );
    }
};


std::unique_ptr<PROPERTY_BASE> CreatePartParamProperty( const PART_PARAM_DEF& aParam )
{
    return std::make_unique<SCH_SYMBOL_PART_PARAM_PROPERTY>( aParam );
}


std::unique_ptr<PROPERTY_BASE> CreatePartTypeProperty()
{
    return std::make_unique<SCH_SYMBOL_PART_TYPE_PROPERTY>();
}


const PART_PARAM_DEF* GetPartParamDef( const PROPERTY_BASE* aProperty )
{
    if( auto paramProp = dynamic_cast<const SCH_SYMBOL_PART_PARAM_PROPERTY*>( aProperty ) )
        return &paramProp->Param();

    return nullptr;
}
