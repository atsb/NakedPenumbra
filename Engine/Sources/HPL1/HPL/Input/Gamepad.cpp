/*
 * Copyright (C) 2006-2010 - Frictional Games
 *
 * This file is part of HPL1 Engine.
 *
 * HPL1 Engine is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * HPL1 Engine is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with HPL1 Engine.  If not, see <http://www.gnu.org/licenses/>.
 */
#include "Input/Gamepad.h"

namespace hpl {

	//////////////////////////////////////////////////////////////////////////
	// CONSTRUCTORS
	//////////////////////////////////////////////////////////////////////////

	//-----------------------------------------------------------------------

	iGamepad::iGamepad(tString asName) : iInputDevice(asName, eInputDeviceType_Gamepad)
	{
	}

	//-----------------------------------------------------------------------

	tString iGamepad::ButtonToString(eGamepadButton aButton)
	{
		switch(aButton)
		{
			case eGamepadButton_A:             return "GP A";
			case eGamepadButton_B:             return "GP B";
			case eGamepadButton_X:             return "GP X";
			case eGamepadButton_Y:             return "GP Y";
			case eGamepadButton_Back:          return "GP Back";
			case eGamepadButton_Guide:         return "GP Guide";
			case eGamepadButton_Start:         return "GP Start";
			case eGamepadButton_LeftStick:     return "GP L3";
			case eGamepadButton_RightStick:    return "GP R3";
			case eGamepadButton_LeftShoulder:  return "GP LB";
			case eGamepadButton_RightShoulder: return "GP RB";
			case eGamepadButton_DPadUp:        return "GP DPadUp";
			case eGamepadButton_DPadDown:      return "GP DPadDown";
			case eGamepadButton_DPadLeft:      return "GP DPadLeft";
			case eGamepadButton_DPadRight:     return "GP DPadRight";
			case eGamepadButton_LeftTrigger:   return "GP LT";
			case eGamepadButton_RightTrigger:  return "GP RT";
			default:                           return "Unknown";
		}
	}

	//-----------------------------------------------------------------------

	eGamepadButton iGamepad::StringToButton(const tString &asName)
	{
		for(int i = 0; i < eGamepadButton_LastEnum; ++i)
		{
			if(ButtonToString((eGamepadButton)i) == asName)
				return (eGamepadButton)i;
		}
		return eGamepadButton_LastEnum;
	}

	//-----------------------------------------------------------------------
}
