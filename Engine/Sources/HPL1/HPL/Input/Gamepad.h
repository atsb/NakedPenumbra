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
#ifndef HPL_GAMEPAD_H
#define HPL_GAMEPAD_H

#include "Input/InputTypes.h"
#include "Input/InputDevice.h"
#include "Math/MathTypes.h"

namespace hpl {

	class iGamepad : public iInputDevice
	{
	public:
		iGamepad(tString asName);
		virtual ~iGamepad(){}

		virtual bool IsConnected()=0;
		virtual tString GetGamepadName()=0;

		virtual bool ButtonIsDown(eGamepadButton aButton)=0;

		/**
		 * Deadzone-filtered axis value: [-1, 1] for sticks, [0, 1] for triggers.
		 */
		virtual float GetAxisValue(eGamepadAxis aAxis)=0;

		/**
		 * Raw normalized axis value without deadzone filtering.
		 */
		virtual float GetRawAxisValue(eGamepadAxis aAxis)=0;

		virtual void SetAxisDeadzone(float afDeadzone)=0;
		virtual float GetAxisDeadzone() const=0;

		virtual void Rumble(float afLowFreq, float afHighFreq, unsigned int alDurationMs)=0;

		static tString ButtonToString(eGamepadButton aButton);
		static eGamepadButton StringToButton(const tString &asName);
	};

};

#endif // HPL_GAMEPAD_H
