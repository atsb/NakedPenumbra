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
#include "Implementation/LowLevelInputSDL.h"

#include "Implementation/MouseSDL.h"
#include "Implementation/KeyboardSDL.h"
#include "Implementation/GamepadSDL.h"
#include "Implementation/LowLevelGraphicsSDL.h"

#include "System/LowLevelSystem.h"

namespace hpl {

	//////////////////////////////////////////////////////////////////////////
	// CONSTRUCTORS
	//////////////////////////////////////////////////////////////////////////

	//-----------------------------------------------------------------------

	cLowLevelInputSDL::cLowLevelInputSDL(iLowLevelGraphics *apLowLevelGraphics)
	{
		mpLowLevelGraphics = apLowLevelGraphics;
		mbAltEnterKeyDown = false;
		LockInput(true);
	}

	//-----------------------------------------------------------------------

	cLowLevelInputSDL::~cLowLevelInputSDL()
	{
	}

	//-----------------------------------------------------------------------

	//////////////////////////////////////////////////////////////////////////
	// PUBLIC METHOD
	//////////////////////////////////////////////////////////////////////////

	//-----------------------------------------------------------------------

	void cLowLevelInputSDL::LockInput(bool abX)
	{
		static_cast<cLowLevelGraphicsSDL*>(mpLowLevelGraphics)->SetMouseGrab(abX);
	}

	//-----------------------------------------------------------------------

	void cLowLevelInputSDL::BeginInputUpdate()
	{
		// Reconcile SDL3 relative/absolute mouse mode before sampling events. SDL3
		// may defer a mode transition during focus changes; this is especially
		// visible when Escape opens the menu while gameplay owns relative mode.
		static_cast<cLowLevelGraphicsSDL *>(mpLowLevelGraphics)->SynchronizeMouseGrab();

		SDL_Event sdlEvent;

		while(SDL_PollEvent(&sdlEvent))
		{
			// Alt+Enter toggles a normal window and fullscreen, allowing screenshots
			// of every shader-quality mode. Consume both key edges so the game UI
			// doesn't also interpret Enter (and leave modifier/key state behind).
			if (sdlEvent.type == SDL_EVENT_WINDOW_FOCUS_LOST)
				mbAltEnterKeyDown = false;
			if (sdlEvent.type == SDL_EVENT_KEY_DOWN &&
				(sdlEvent.key.key == SDLK_RETURN || sdlEvent.key.key == SDLK_KP_ENTER) &&
				(sdlEvent.key.mod & SDL_KMOD_ALT) != 0)
			{
				if (!sdlEvent.key.repeat)
					static_cast<cLowLevelGraphicsSDL *>(mpLowLevelGraphics)->ToggleFullscreen();
				mbAltEnterKeyDown = true;
				continue;
			}
			if (sdlEvent.type == SDL_EVENT_KEY_UP && mbAltEnterKeyDown &&
				(sdlEvent.key.key == SDLK_RETURN || sdlEvent.key.key == SDLK_KP_ENTER))
			{
				mbAltEnterKeyDown = false;
				continue;
			}

			// Fullscreen/display changes can arrive asynchronously in SDL3.
			// Refresh the drawable size before this frame's mouse input and
			// rendering consume stale dimensions.
			if (sdlEvent.type == SDL_EVENT_WINDOW_RESIZED ||
				sdlEvent.type == SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED ||
				sdlEvent.type == SDL_EVENT_WINDOW_DISPLAY_CHANGED)
			{
				static_cast<cLowLevelGraphicsSDL *>(mpLowLevelGraphics)->RefreshScreenSize();
			}
			mlstEvents.push_back(sdlEvent);
		}
	}

	//-----------------------------------------------------------------------

	void cLowLevelInputSDL::EndInputUpdate()
	{
		mlstEvents.clear();
	}

	//-----------------------------------------------------------------------

	iMouse* cLowLevelInputSDL::CreateMouse()
	{
		return hplNew( cMouseSDL,(this,mpLowLevelGraphics));
	}

	//-----------------------------------------------------------------------

	iKeyboard* cLowLevelInputSDL::CreateKeyboard()
	{
		return hplNew( cKeyboardSDL,(this) );
	}

	//-----------------------------------------------------------------------

	iGamepad* cLowLevelInputSDL::CreateGamepad()
	{
		return hplNew( cGamepadSDL,(this) );
	}

	//-----------------------------------------------------------------------

}
