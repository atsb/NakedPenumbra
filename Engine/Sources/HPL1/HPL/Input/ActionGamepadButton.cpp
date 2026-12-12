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
#include "Input/ActionGamepadButton.h"
#include "Input/Input.h"
#include "Input/Gamepad.h"

namespace hpl
{
	//////////////////////////////////////////////////////////////////////////
	// CONSTRUCTORS
	//////////////////////////////////////////////////////////////////////////

	//-----------------------------------------------------------------------

	cActionGamepadButton::cActionGamepadButton(tString asName, cInput *apInput, eGamepadButton aButton)
		: iAction(asName)
	{
		mButton = aButton;
		mpInput = apInput;
	}

	//-----------------------------------------------------------------------

	//////////////////////////////////////////////////////////////////////////
	// PUBLIC METHODS
	//////////////////////////////////////////////////////////////////////////

	//-----------------------------------------------------------------------

	bool cActionGamepadButton::IsTriggerd()
	{
		iGamepad *pGamepad = mpInput ? mpInput->GetGamepad() : NULL;
		if(pGamepad == NULL) return false;

		return pGamepad->ButtonIsDown(mButton);
	}

	//-----------------------------------------------------------------------

	float cActionGamepadButton::GetValue()
	{
		iGamepad *pGamepad = mpInput ? mpInput->GetGamepad() : NULL;
		if(pGamepad == NULL) return 0.0f;

		if(mButton == eGamepadButton_LeftTrigger)
			return pGamepad->GetAxisValue(eGamepadAxis_TriggerLeft);
		if(mButton == eGamepadButton_RightTrigger)
			return pGamepad->GetAxisValue(eGamepadAxis_TriggerRight);

		return pGamepad->ButtonIsDown(mButton) ? 1.0f : 0.0f;
	}

	//-----------------------------------------------------------------------

	tString cActionGamepadButton::GetInputName()
	{
		return iGamepad::ButtonToString(mButton);
	}

	//-----------------------------------------------------------------------
}
