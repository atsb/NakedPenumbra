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
#include "Implementation/GamepadSDL.h"

#include <cmath>
#include <algorithm>

#include "Implementation/LowLevelInputSDL.h"
#include "System/LowLevelSystem.h"

namespace hpl {

	namespace {
		const float kTriggerPressThreshold   = 0.35f;
		const float kTriggerReleaseThreshold = 0.22f;

		float NormalizeSignedAxis(Sint16 alVal)
		{
			if(alVal >= 0)
				return static_cast<float>(alVal) / 32767.0f;
			return static_cast<float>(alVal) / 32768.0f;
		}

		float NormalizeTriggerAxis(Sint16 alVal)
		{
			if(alVal <= 0) return 0.0f;
			float fVal = static_cast<float>(alVal) / 32767.0f;
			return fVal > 1.0f ? 1.0f : fVal;
		}
	}

	//////////////////////////////////////////////////////////////////////////
	// CONSTRUCTORS
	//////////////////////////////////////////////////////////////////////////

	//-----------------------------------------------------------------------

	cGamepadSDL::cGamepadSDL(cLowLevelInputSDL *apLowLevelInputSDL)
		: iGamepad("SDL3 Portable Gamepad")
	{
		mpLowLevelInputSDL = apLowLevelInputSDL;
		mpGamepad = NULL;
		mActiveInstanceId = 0;
		mfDeadzone = 0.15f;

		mvButtonArray.assign(eGamepadButton_LastEnum, false);
		mvRawAxisArray.assign(eGamepadAxis_LastEnum, 0.0f);
		mvAxisArray.assign(eGamepadAxis_LastEnum, 0.0f);

		if(SDL_WasInit(SDL_INIT_GAMEPAD) == 0)
		{
			if(!SDL_InitSubSystem(SDL_INIT_GAMEPAD))
			{
				Warning("SDL3 Gamepad subsystem could not be initialized: %s\n", SDL_GetError());
			}
		}

		TryOpenFirstAvailable();
	}

	//-----------------------------------------------------------------------

	cGamepadSDL::~cGamepadSDL()
	{
		CloseActiveGamepad();
	}

	//-----------------------------------------------------------------------

	//////////////////////////////////////////////////////////////////////////
	// PUBLIC METHODS
	//////////////////////////////////////////////////////////////////////////

	//-----------------------------------------------------------------------

	void cGamepadSDL::Update()
	{
		// Process hot-plug and disconnect events collected by cLowLevelInputSDL.
		for(std::list<SDL_Event>::iterator it = mpLowLevelInputSDL->mlstEvents.begin();
			it != mpLowLevelInputSDL->mlstEvents.end(); ++it)
		{
			const SDL_Event &ev = *it;
			if(ev.type == SDL_EVENT_GAMEPAD_ADDED)
			{
				if(mpGamepad == NULL)
				{
					OpenByInstanceId(ev.gdevice.which);
				}
			}
			else if(ev.type == SDL_EVENT_GAMEPAD_REMOVED)
			{
				if(mpGamepad != NULL && ev.gdevice.which == mActiveInstanceId)
				{
					Log("SDL3 Gamepad disconnected\n");
					CloseActiveGamepad();
					TryOpenFirstAvailable();
				}
			}
		}

		if(mpGamepad != NULL && !SDL_GamepadConnected(mpGamepad))
		{
			Log("SDL3 Gamepad connection lost\n");
			CloseActiveGamepad();
			TryOpenFirstAvailable();
		}

		if(mpGamepad == NULL)
		{
			ClearState();
			return;
		}

		// Sample standard digital buttons.
		mvButtonArray[eGamepadButton_A]             = SDL_GetGamepadButton(mpGamepad, SDL_GAMEPAD_BUTTON_SOUTH);
		mvButtonArray[eGamepadButton_B]             = SDL_GetGamepadButton(mpGamepad, SDL_GAMEPAD_BUTTON_EAST);
		mvButtonArray[eGamepadButton_X]             = SDL_GetGamepadButton(mpGamepad, SDL_GAMEPAD_BUTTON_WEST);
		mvButtonArray[eGamepadButton_Y]             = SDL_GetGamepadButton(mpGamepad, SDL_GAMEPAD_BUTTON_NORTH);
		mvButtonArray[eGamepadButton_Back]          = SDL_GetGamepadButton(mpGamepad, SDL_GAMEPAD_BUTTON_BACK);
		mvButtonArray[eGamepadButton_Guide]         = SDL_GetGamepadButton(mpGamepad, SDL_GAMEPAD_BUTTON_GUIDE);
		mvButtonArray[eGamepadButton_Start]         = SDL_GetGamepadButton(mpGamepad, SDL_GAMEPAD_BUTTON_START);
		mvButtonArray[eGamepadButton_LeftStick]     = SDL_GetGamepadButton(mpGamepad, SDL_GAMEPAD_BUTTON_LEFT_STICK);
		mvButtonArray[eGamepadButton_RightStick]    = SDL_GetGamepadButton(mpGamepad, SDL_GAMEPAD_BUTTON_RIGHT_STICK);
		mvButtonArray[eGamepadButton_LeftShoulder]  = SDL_GetGamepadButton(mpGamepad, SDL_GAMEPAD_BUTTON_LEFT_SHOULDER);
		mvButtonArray[eGamepadButton_RightShoulder] = SDL_GetGamepadButton(mpGamepad, SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER);
		mvButtonArray[eGamepadButton_DPadUp]        = SDL_GetGamepadButton(mpGamepad, SDL_GAMEPAD_BUTTON_DPAD_UP);
		mvButtonArray[eGamepadButton_DPadDown]      = SDL_GetGamepadButton(mpGamepad, SDL_GAMEPAD_BUTTON_DPAD_DOWN);
		mvButtonArray[eGamepadButton_DPadLeft]      = SDL_GetGamepadButton(mpGamepad, SDL_GAMEPAD_BUTTON_DPAD_LEFT);
		mvButtonArray[eGamepadButton_DPadRight]     = SDL_GetGamepadButton(mpGamepad, SDL_GAMEPAD_BUTTON_DPAD_RIGHT);

		// Sample raw analog axes.
		mvRawAxisArray[eGamepadAxis_LeftX]        = NormalizeSignedAxis(SDL_GetGamepadAxis(mpGamepad, SDL_GAMEPAD_AXIS_LEFTX));
		mvRawAxisArray[eGamepadAxis_LeftY]        = NormalizeSignedAxis(SDL_GetGamepadAxis(mpGamepad, SDL_GAMEPAD_AXIS_LEFTY));
		mvRawAxisArray[eGamepadAxis_RightX]       = NormalizeSignedAxis(SDL_GetGamepadAxis(mpGamepad, SDL_GAMEPAD_AXIS_RIGHTX));
		mvRawAxisArray[eGamepadAxis_RightY]       = NormalizeSignedAxis(SDL_GetGamepadAxis(mpGamepad, SDL_GAMEPAD_AXIS_RIGHTY));
		mvRawAxisArray[eGamepadAxis_TriggerLeft]  = NormalizeTriggerAxis(SDL_GetGamepadAxis(mpGamepad, SDL_GAMEPAD_AXIS_LEFT_TRIGGER));
		mvRawAxisArray[eGamepadAxis_TriggerRight] = NormalizeTriggerAxis(SDL_GetGamepadAxis(mpGamepad, SDL_GAMEPAD_AXIS_RIGHT_TRIGGER));

		// Apply smooth radial deadzone to both thumbsticks.
		ApplyRadialDeadzone(
			mvRawAxisArray[eGamepadAxis_LeftX],
			mvRawAxisArray[eGamepadAxis_LeftY],
			mvAxisArray[eGamepadAxis_LeftX],
			mvAxisArray[eGamepadAxis_LeftY]);

		ApplyRadialDeadzone(
			mvRawAxisArray[eGamepadAxis_RightX],
			mvRawAxisArray[eGamepadAxis_RightY],
			mvAxisArray[eGamepadAxis_RightX],
			mvAxisArray[eGamepadAxis_RightY]);

		// Apply small deadzone to analog triggers.
		const float fTriggerDeadzone = 0.05f;
		for(int i = eGamepadAxis_TriggerLeft; i <= eGamepadAxis_TriggerRight; ++i)
		{
			float fRaw = mvRawAxisArray[i];
			if(fRaw <= fTriggerDeadzone)
				mvAxisArray[i] = 0.0f;
			else
				mvAxisArray[i] = (fRaw - fTriggerDeadzone) / (1.0f - fTriggerDeadzone);
		}

		// Convert analog triggers into hysteresis-stabilized digital buttons for rebindable actions.
		float fLT = mvAxisArray[eGamepadAxis_TriggerLeft];
		if(mvButtonArray[eGamepadButton_LeftTrigger])
			mvButtonArray[eGamepadButton_LeftTrigger] = (fLT >= kTriggerReleaseThreshold);
		else
			mvButtonArray[eGamepadButton_LeftTrigger] = (fLT >= kTriggerPressThreshold);

		float fRT = mvAxisArray[eGamepadAxis_TriggerRight];
		if(mvButtonArray[eGamepadButton_RightTrigger])
			mvButtonArray[eGamepadButton_RightTrigger] = (fRT >= kTriggerReleaseThreshold);
		else
			mvButtonArray[eGamepadButton_RightTrigger] = (fRT >= kTriggerPressThreshold);
	}

	//-----------------------------------------------------------------------

	bool cGamepadSDL::IsConnected()
	{
		return mpGamepad != NULL && SDL_GamepadConnected(mpGamepad);
	}

	//-----------------------------------------------------------------------

	tString cGamepadSDL::GetGamepadName()
	{
		if(mpGamepad == NULL) return "";
		const char *pName = SDL_GetGamepadName(mpGamepad);
		return pName ? tString(pName) : tString("SDL3 Gamepad");
	}

	//-----------------------------------------------------------------------

	bool cGamepadSDL::ButtonIsDown(eGamepadButton aButton)
	{
		if(aButton < 0 || aButton >= eGamepadButton_LastEnum) return false;
		return mvButtonArray[aButton];
	}

	//-----------------------------------------------------------------------

	float cGamepadSDL::GetAxisValue(eGamepadAxis aAxis)
	{
		if(aAxis < 0 || aAxis >= eGamepadAxis_LastEnum) return 0.0f;
		return mvAxisArray[aAxis];
	}

	//-----------------------------------------------------------------------

	float cGamepadSDL::GetRawAxisValue(eGamepadAxis aAxis)
	{
		if(aAxis < 0 || aAxis >= eGamepadAxis_LastEnum) return 0.0f;
		return mvRawAxisArray[aAxis];
	}

	//-----------------------------------------------------------------------

	void cGamepadSDL::SetAxisDeadzone(float afDeadzone)
	{
		if(afDeadzone < 0.02f) afDeadzone = 0.02f;
		if(afDeadzone > 0.60f) afDeadzone = 0.60f;
		mfDeadzone = afDeadzone;
	}

	//-----------------------------------------------------------------------

	void cGamepadSDL::Rumble(float afLowFreq, float afHighFreq, unsigned int alDurationMs)
	{
		if(mpGamepad == NULL) return;
		float fLow = afLowFreq < 0.0f ? 0.0f : (afLowFreq > 1.0f ? 1.0f : afLowFreq);
		float fHigh = afHighFreq < 0.0f ? 0.0f : (afHighFreq > 1.0f ? 1.0f : afHighFreq);
		Uint16 lLow = static_cast<Uint16>(fLow * 65535.0f);
		Uint16 lHigh = static_cast<Uint16>(fHigh * 65535.0f);
		SDL_RumbleGamepad(mpGamepad, lLow, lHigh, static_cast<Uint32>(alDurationMs));
	}

	//-----------------------------------------------------------------------

	//////////////////////////////////////////////////////////////////////////
	// PRIVATE METHODS
	//////////////////////////////////////////////////////////////////////////

	//-----------------------------------------------------------------------

	void cGamepadSDL::TryOpenFirstAvailable()
	{
		if(SDL_WasInit(SDL_INIT_GAMEPAD) == 0) return;

		int lCount = 0;
		SDL_JoystickID *pIds = SDL_GetGamepads(&lCount);
		if(pIds == NULL) return;

		for(int i = 0; i < lCount; ++i)
		{
			OpenByInstanceId(pIds[i]);
			if(mpGamepad != NULL) break;
		}

		SDL_free(pIds);
	}

	//-----------------------------------------------------------------------

	void cGamepadSDL::OpenByInstanceId(SDL_JoystickID aId)
	{
		SDL_Gamepad *pOpened = SDL_OpenGamepad(aId);
		if(pOpened == NULL)
		{
			Warning("Failed to open SDL3 gamepad id %u: %s\n", static_cast<unsigned int>(aId), SDL_GetError());
			return;
		}

		CloseActiveGamepad();
		mpGamepad = pOpened;
		mActiveInstanceId = SDL_GetGamepadID(mpGamepad);
		const char *pName = SDL_GetGamepadName(mpGamepad);
		Log("SDL3 Gamepad connected: %s (id=%u)\n",
			pName ? pName : "Unknown",
			static_cast<unsigned int>(mActiveInstanceId));
	}

	//-----------------------------------------------------------------------

	void cGamepadSDL::CloseActiveGamepad()
	{
		if(mpGamepad != NULL)
		{
			SDL_CloseGamepad(mpGamepad);
			mpGamepad = NULL;
		}
		mActiveInstanceId = 0;
		ClearState();
	}

	//-----------------------------------------------------------------------

	void cGamepadSDL::ClearState()
	{
		mvButtonArray.assign(eGamepadButton_LastEnum, false);
		mvRawAxisArray.assign(eGamepadAxis_LastEnum, 0.0f);
		mvAxisArray.assign(eGamepadAxis_LastEnum, 0.0f);
	}

	//-----------------------------------------------------------------------

	void cGamepadSDL::ApplyRadialDeadzone(float afRawX, float afRawY, float &afOutX, float &afOutY) const
	{
		float fMag = std::sqrt(afRawX * afRawX + afRawY * afRawY);
		if(fMag <= mfDeadzone || mfDeadzone >= 0.99f)
		{
			afOutX = 0.0f;
			afOutY = 0.0f;
			return;
		}

		float fScaled = (fMag - mfDeadzone) / (1.0f - mfDeadzone);
		if(fScaled > 1.0f) fScaled = 1.0f;

		float fFactor = fScaled / fMag;
		afOutX = afRawX * fFactor;
		afOutY = afRawY * fFactor;
	}

	//-----------------------------------------------------------------------
}
