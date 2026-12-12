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
#ifndef HPL_GAMEPAD_SDL_H
#define HPL_GAMEPAD_SDL_H

#include <vector>
#include <SDL3/SDL.h>

#include "Input/Gamepad.h"

namespace hpl {

	class cLowLevelInputSDL;

	class cGamepadSDL : public iGamepad
	{
	public:
		cGamepadSDL(cLowLevelInputSDL *apLowLevelInputSDL);
		~cGamepadSDL();

		void Update();

		bool IsConnected();
		tString GetGamepadName();

		bool ButtonIsDown(eGamepadButton aButton);

		float GetAxisValue(eGamepadAxis aAxis);
		float GetRawAxisValue(eGamepadAxis aAxis);

		void SetAxisDeadzone(float afDeadzone);
		float GetAxisDeadzone() const { return mfDeadzone; }

		void Rumble(float afLowFreq, float afHighFreq, unsigned int alDurationMs);

	private:
		void TryOpenFirstAvailable();
		void OpenByInstanceId(SDL_JoystickID aId);
		void CloseActiveGamepad();
		void ClearState();
		void ApplyRadialDeadzone(float afRawX, float afRawY, float &afOutX, float &afOutY) const;

		cLowLevelInputSDL *mpLowLevelInputSDL;
		SDL_Gamepad *mpGamepad;
		SDL_JoystickID mActiveInstanceId;

		std::vector<bool> mvButtonArray;
		std::vector<float> mvRawAxisArray;
		std::vector<float> mvAxisArray;

		float mfDeadzone;
	};

};

#endif // HPL_GAMEPAD_SDL_H
