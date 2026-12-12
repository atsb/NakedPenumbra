/*
 * Copyright (C) 2006-2010 - Frictional Games
 *
 * This file is part of Penumbra Overture.
 *
 * Penumbra Overture is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * Penumbra Overture is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with Penumbra Overture.  If not, see <http://www.gnu.org/licenses/>.
 */
#include "ButtonHandler.h"

#include "Init.h"
#include "Player.h"
#include "Inventory.h"
#include "Notebook.h"
#include "NumericalPanel.h"
#include "IntroStory.h"
#include "SaveHandler.h"
#include "MapHandler.h"
#include "DeathMenu.h"
#include "MapLoadText.h"
#include "PreMenu.h"
#include "Credits.h"
#include "DemoEndText.h"

#include "MainMenu.h"

struct cButtonHandlerAction
{
	tString msName;
	tString msType;
	int mlVal;
	bool mbConfig;
};

static tString gsLastPlayerAction = "GlowStick";
static cButtonHandlerAction gvDefaultActions[] = {
{"Forward","Keyboard",eKey_w,true},
{"Backward","Keyboard",eKey_s,true},
{"Left","Keyboard",eKey_a,true},
{"Right","Keyboard",eKey_d,true},

{"LeanLeft","Keyboard",eKey_q,true},
{"LeanRight","Keyboard",eKey_e,true},

{"Run","Keyboard",eKey_LSHIFT,true},
{"Jump","Keyboard",eKey_SPACE,true},
{"Crouch","Keyboard",eKey_LCTRL,true},

{"InteractMode","Keyboard",eKey_r,true},
{"LookMode","MouseButton",eMButton_Middle,true},

{"Holster","Keyboard",eKey_x,true},

{"Examine","MouseButton",eMButton_Right,true},
{"Interact","MouseButton",eMButton_Left,true},

{"Inventory","Keyboard",eKey_TAB,true},
{"NoteBook","Keyboard",eKey_n,true},
{"PersonalNotes","Keyboard",eKey_p,true},

{"WheelUp","MouseButton",eMButton_WheelUp,true},
{"WheelDown","MouseButton",eMButton_WheelDown,true},

{"Flashlight","Keyboard",eKey_f,true},
{"GlowStick","Keyboard",eKey_g,true},

{"Escape","Keyboard",eKey_ESCAPE,false},
{"Enter","Keyboard",eKey_RETURN,false},
{"MouseClick","MouseButton",eMButton_Left,false},
{"MouseClickRight","MouseButton",eMButton_Right,false},

{"RightClick","MouseButton",eMButton_Right,false},
{"LeftClick","MouseButton",eMButton_Left,false},

{"One","Keyboard",eKey_1,false},
{"Two","Keyboard",eKey_2,false},
{"Three","Keyboard",eKey_3,false},
{"Four","Keyboard",eKey_4,false},
{"Five","Keyboard",eKey_5,false},
{"Six","Keyboard",eKey_6,false},
{"Seven","Keyboard",eKey_7,false},
{"Eight","Keyboard",eKey_8,false},
{"Nine","Keyboard",eKey_9,false},

//Debug:
{"ResetGame","Keyboard",eKey_F1,false},
{"SaveGame","Keyboard",eKey_F4,false},
{"LoadGame","Keyboard",eKey_F5,false},
#ifdef __APPLE__
{"QuitGame","Keyboard",eKeyModifier_META | eKey_q,false},
#endif
//{"LockInput","Keyboard",eKey_k,false},
{"Screenshot","Keyboard",eKey_F12,false},

//{"Hit","Keyboard",eKey_h,false},
//{"Log","Keyboard",eKey_l,false},
//{"Taunt","Keyboard",eKey_t,false},
{"PrintLog","Keyboard",eKey_l,false},

{"","",0,false}
};

// Default plug-and-play SDL3 gamepad bindings (secondary actions so keyboard/mouse
// stays intact and both input methods work simultaneously out of the box).
static cButtonHandlerAction gvDefaultGamepadActions[] = {
{"Forward","None",-1,true},
{"Backward","None",-1,true},
{"Left","None",-1,true},
{"Right","None",-1,true},

{"LeanLeft","GamepadButton",eGamepadButton_LeftShoulder,true},
{"LeanRight","GamepadButton",eGamepadButton_RightShoulder,true},

{"Run","GamepadButton",eGamepadButton_LeftStick,true},
{"Jump","GamepadButton",eGamepadButton_A,true},
{"Crouch","GamepadButton",eGamepadButton_B,true},

{"InteractMode","GamepadButton",eGamepadButton_RightStick,true},
{"LookMode","GamepadButton",eGamepadButton_DPadRight,true},

{"Holster","GamepadButton",eGamepadButton_DPadLeft,true},

{"Examine","GamepadButton",eGamepadButton_LeftTrigger,true},
{"Interact","GamepadButton",eGamepadButton_RightTrigger,true},

{"Inventory","GamepadButton",eGamepadButton_Back,true},
{"NoteBook","GamepadButton",eGamepadButton_DPadUp,true},
{"PersonalNotes","GamepadButton",eGamepadButton_DPadDown,true},

{"WheelUp","GamepadButton",eGamepadButton_DPadUp,false},
{"WheelDown","GamepadButton",eGamepadButton_DPadDown,false},

{"Flashlight","GamepadButton",eGamepadButton_X,true},
{"GlowStick","GamepadButton",eGamepadButton_Y,true},

{"Escape","GamepadButton",eGamepadButton_Start,false},

{"","",0,false}
};

namespace {
	float ApplyStickCurve(float afVal)
	{
		float fAbs = afVal < 0.0f ? -afVal : afVal;
		float fCurved = 0.35f * fAbs + 0.65f * fAbs * fAbs;
		return afVal < 0.0f ? -fCurved : fCurved;
	}
}

//////////////////////////////////////////////////////////////////////////
// CONSTRUCTORS
//////////////////////////////////////////////////////////////////////////

//-----------------------------------------------------------------------

cButtonHandler::cButtonHandler(cInit *apInit)  : iUpdateable("ButtonHandler")
{
	mpInit = apInit;

	mpInput = mpInit->mpGame->GetInput();
	mpLowLevelGraphics = mpInit->mpGame->GetGraphics()->GetLowLevel();
	if(mpInit->mbHasHaptics)
		mpLowLevelHaptic = mpInit->mpGame->GetHaptic()->GetLowLevel();
	else
		mpLowLevelHaptic = NULL;

	
	mState = eButtonHandlerState_Game;

	mlNumOfActions =0;

	mbPadUiConfirmDown = false;
	mbPadUiConfirmPressed = false;
	mbPadUiConfirmReleased = false;
	mbPadUiConfirmDoubleClick = false;
	mfPadUiConfirmDoubleTimer = -1.0f;

	mbPadUiSecondaryDown = false;
	mbPadUiSecondaryPressed = false;
	mbPadUiSecondaryReleased = false;

	mbPadUiBackDown = false;
	mbPadUiBackPressed = false;

	mbGamepadSprintLatched = false;

	// INIT ALL PRIMARY ACTIONS USED
	cButtonHandlerAction *pBHAction = &gvDefaultActions[0];
	while(pBHAction->msName != "")
	{
		tString sName = pBHAction->msName;
		tString sType = mpInit->mpConfig->GetString("Keys",sName+"_Type",pBHAction->msType);
		tString sVal = mpInit->mpConfig->GetString("Keys",sName+"_Val",cString::ToString(pBHAction->mlVal));

		iAction *pAction = ActionFromTypeAndVal(sName, sType, sVal);
		if(pAction)
		{
			mpInput->AddAction(pAction);
		}
		else
		{
			Warning("Couldn't create action from '%s' and %d\n",pBHAction->msType.c_str(),
																pBHAction->mlVal);
		}
		
		++pBHAction;
		++mlNumOfActions;
	}

	// INIT ALL SECONDARY (GAMEPAD) ACTIONS USED
	cButtonHandlerAction *pGPAction = &gvDefaultGamepadActions[0];
	while(pGPAction->msName != "")
	{
		tString sName = pGPAction->msName;
		tString sType = pGPAction->mbConfig
			? mpInit->mpConfig->GetString("GamepadKeys", sName+"_Type", pGPAction->msType)
			: pGPAction->msType;
		tString sVal = pGPAction->mbConfig
			? mpInit->mpConfig->GetString("GamepadKeys", sName+"_Val", cString::ToString(pGPAction->mlVal))
			: cString::ToString(pGPAction->mlVal);

		if(sType != "" && sType != "None")
		{
			iAction *pAction = ActionFromTypeAndVal(sName, sType, sVal);
			if(pAction)
			{
				mpInput->AddSecondaryAction(pAction);
			}
		}

		++pGPAction;
	}

	// LOAD SETTINGS
	mfMouseSensitivity = mpInit->mpConfig->GetFloat("Controls","MouseSensitivity",1.0f);
	mbInvertMouseY = mpInit->mpConfig->GetBool("Controls","InvertMouseY",false);
	mbToggleCrouch = mpInit->mpConfig->GetBool("Controls","ToggleCrouch",true);

	mfGamepadSensitivity = mpInit->mpConfig->GetFloat("Controls","GamepadSensitivity",1.2f);
	mfGamepadDeadzone = mpInit->mpConfig->GetFloat("Controls","GamepadDeadzone",0.15f);
	mbInvertGamepadY = mpInit->mpConfig->GetBool("Controls","InvertGamepadY",false);
	ApplyGamepadSettings();
}

//-----------------------------------------------------------------------

cButtonHandler::~cButtonHandler(void)
{
	
}

//-----------------------------------------------------------------------

//////////////////////////////////////////////////////////////////////////
// PUBLIC METHODS
//////////////////////////////////////////////////////////////////////////

//-----------------------------------------------------------------------

void cButtonHandler::ChangeState(eButtonHandlerState aState)
{
	mState = aState;
}

//-----------------------------------------------------------------------

void cButtonHandler::OnStart()
{
	mpPlayer = mpInit->mpPlayer;
}

//-----------------------------------------------------------------------

void cButtonHandler::OnPostSceneDraw()
{
	if(mpInit->mpGame->GetGraphics()->GetRenderer3D()->GetDebugFlags() & eRendererDebugFlag_LogRendering)
	{
		Log("-------------- STOP RENDERING LOG ------------------------\n");
		mpInit->mpGame->GetGraphics()->GetRenderer3D()->SetDebugFlags(0);
	}
}

void cButtonHandler::Update(float afTimeStep)
{
	static bool bLockState = true;
	UpdateGamepadUiState(afTimeStep);

	///////////////////////////////////
	// GLOBAL Key Strokes
	///////////////////////////////////
	if(mpInput->BecameTriggerd("QuitGame"))
	{
		mpInit->mpGame->Exit();
	}
	if(mpInput->BecameTriggerd("Screenshot"))
	{
		int lCount = 1;
		tString sFileName = "screenshot000.bmp";
		while(FileExists(cString::To16Char(sFileName)))
		{
			sFileName = "screenshot";
            if(lCount < 10)sFileName+= "00";
			else if(lCount < 100)sFileName+= "0";
			sFileName += cString::ToString(lCount);
			sFileName += ".bmp";
			++lCount;
		}

		mpInit->mpGame->GetGraphics()->GetLowLevel()->SaveScreenToBMP(sFileName);
	}
	if(mpInput->BecameTriggerd("LockInput"))
	{
#ifndef WIN32
		bLockState = !bLockState;
		mpInit->mpGame->GetInput()->GetLowLevel()->LockInput(bLockState);
#endif
	}
	///////////////////////////////////
	// DEMO END TEXT
	///////////////////////////////////
	if(mState == eButtonHandlerState_DemoEndText)
	{
		if(	mpInput->BecameTriggerd("Escape") || mbPadUiBackPressed)	
			mpInit->mpDemoEndText->OnButtonDown();
		if(mpInput->BecameTriggerd("LeftClick") || mbPadUiConfirmPressed)
			mpInit->mpDemoEndText->OnMouseDown(eMButton_Left);
		if(mpInput->BecameTriggerd("RightClick") || mbPadUiSecondaryPressed)
			mpInit->mpDemoEndText->OnMouseDown(eMButton_Right);
	}
	///////////////////////////////////
	// CREDITS STATE
	///////////////////////////////////
	else if(mState == eButtonHandlerState_Credits)
	{
		if(	mpInput->BecameTriggerd("Escape") || mbPadUiBackPressed)	
			mpInit->mpCredits->OnButtonDown();
		if(mpInput->BecameTriggerd("LeftClick") || mbPadUiConfirmPressed)
			mpInit->mpCredits->OnMouseDown(eMButton_Left);
		if(mpInput->BecameTriggerd("RightClick") || mbPadUiSecondaryPressed)
			mpInit->mpCredits->OnMouseDown(eMButton_Right);
	}
	///////////////////////////////////
	// PRE MENU STATE
	///////////////////////////////////
	else if(mState == eButtonHandlerState_PreMenu)
	{
		if(	mpInput->BecameTriggerd("Escape") || mbPadUiBackPressed)	
			mpInit->mpPreMenu->OnButtonDown();
		if(mpInput->BecameTriggerd("LeftClick") || mbPadUiConfirmPressed)
			mpInit->mpPreMenu->OnMouseDown(eMButton_Left);
		if(mpInput->BecameTriggerd("RightClick") || mbPadUiSecondaryPressed)
			mpInit->mpPreMenu->OnMouseDown(eMButton_Right);
	}
	///////////////////////////////////
	// MAP LOAD TEXT STATE
	///////////////////////////////////
	else if(mState == eButtonHandlerState_MapLoadText)
	{
		if(	mpInput->BecameTriggerd("Escape") ||
			mpInput->BecameTriggerd("RightClick") ||
			mpInput->BecameTriggerd("LeftClick") ||
			mbPadUiConfirmPressed ||
			mbPadUiSecondaryPressed ||
			mbPadUiBackPressed)
		{
			mpInit->mpMapLoadText->SetActive(false);
		}
	}
	///////////////////////////////////
	// MAIN MENU BUTTON STATE
	///////////////////////////////////
	else if(mState == eButtonHandlerState_MainMenu)
	{
		// When the MainMenu is actively waiting for a key/button press to rebind
		// an action, let MainMenu consume the press without closing or clicking widgets.
		bool bWaitingForBind = mpInit->mpMainMenu->IsWaitingForInput();
		if(!bWaitingForBind)
		{
			if(mpInput->BecameTriggerd("Escape") || mbPadUiBackPressed)
			{
				mpInit->mpMainMenu->Exit();
			}

			if(	mpInput->BecameTriggerd("RightClick") ||
				(mpInit->mbHasHaptics && mpInput->BecameTriggerd("MouseClickRight")) ||
				mbPadUiSecondaryPressed)
			{
				mpInit->mpMainMenu->OnMouseDown(eMButton_Right);
				mpInput->BecameTriggerd("Examine");
			}
			if(mpInput->WasTriggerd("RightClick") || mbPadUiSecondaryReleased)
			{
				mpInit->mpMainMenu->OnMouseUp(eMButton_Right);
			}
			if(mpInput->DoubleTriggerd("RightClick",0.15f))
			{
				mpInit->mpMainMenu->OnMouseDoubleClick(eMButton_Right);
			}

			if(	mpInput->BecameTriggerd("LeftClick") || 
				(mpInit->mbHasHaptics && mpInput->BecameTriggerd("MouseClick")) ||
				mbPadUiConfirmPressed)
			{
				mpInit->mpMainMenu->OnMouseDown(eMButton_Left);
				mpInput->BecameTriggerd("Interact");
			}
			if(mpInput->WasTriggerd("LeftClick") || mbPadUiConfirmReleased)
			{
				mpInit->mpMainMenu->OnMouseUp(eMButton_Left);
			}
			if(mpInput->DoubleTriggerd("LeftClick",0.15f) || mbPadUiConfirmDoubleClick)
			{
				mpInit->mpMainMenu->OnMouseDoubleClick(eMButton_Left);
			}
		}

		cVector2f vPadCursor = GetGamepadCursorDelta(afTimeStep);
		if(mpInit->mbHasHaptics)
		{
			mpInit->mpMainMenu->AddMousePos(mpLowLevelHaptic->GetRelativeVirtualMousePos() * mfMouseSensitivity);

			cVector2f vRel = mpInput->GetMouse()->GetRelPosition();
			mpInit->mpMainMenu->AddMousePos(vRel * mfMouseSensitivity + vPadCursor);
		}
		else
		{
			// HPL1 menus use their own virtual 800x600 cursor. Keep this cursor
			// delta-driven, as in the original SDL backend: SDL3 absolute positions
			// can be reported in a different coordinate space at 1080p/high-DPI and
			// can become stale when ESC switches relative mouse mode.
			cVector2f vRel = mpInput->GetMouse()->GetRelPosition();
			mpInit->mpMainMenu->AddMousePos(vRel * mfMouseSensitivity + vPadCursor);
		}
		
	}
	///////////////////////////////////
	// INTRO BUTTON STATE
	///////////////////////////////////
	else if(mState == eButtonHandlerState_Intro)
	{
		if(mpInput->BecameTriggerd("Escape") || mbPadUiBackPressed || mbPadUiConfirmPressed)
		{
			mpInit->mpIntroStory->Exit();
		}
	}
	///////////////////////////////////
	// GAME BUTTON STATE
	///////////////////////////////////
	else if(mState == eButtonHandlerState_Game)
	{
		///////////////////////////////////////
		// Global ////////////////////
		/*if(mpInput->BecameTriggerd("ResetGame"))
		{
			mpInit->ResetGame(true);
			mpInit->mpMapHandler->Load(	mpInit->msStartMap,mpInit->msStartLink);
		}*/
		if(mpInit->mbAllowQuickSave)
		{
			if(mpInput->BecameTriggerd("SaveGame"))
			{
				mpInit->mpSaveHandler->AutoSave(_W("auto"),5);
			}
			if(mpInput->BecameTriggerd("LoadGame"))
			{
				mpInit->mpSaveHandler->AutoLoad(_W("auto"));
			}
		}
		if(mpInput->BecameTriggerd("PrintLog"))
		{
			Log("-------------- START RENDERING LOG ------------------------\n");
			mpInit->mpGame->GetGraphics()->GetRenderer3D()->SetDebugFlags(eRendererDebugFlag_LogRendering);
		}
		//Check if no jump is pressed always.
		bool bPlayerStateIsActive = false;
		///////////////////////////////////////
		// Death menu ////////////////////
		if(mpInit->mpDeathMenu->IsActive())
		{
			if(mpInput->BecameTriggerd("Escape") || mbPadUiBackPressed)
			{
				mpInit->mpGame->GetUpdater()->Reset();
				mpInit->mpMainMenu->SetActive(true);
			}

			if(mpInput->BecameTriggerd("RightClick") || mbPadUiSecondaryPressed)
			{
				mpInit->mpDeathMenu->OnMouseDown(eMButton_Right);
				mpInput->BecameTriggerd("Examine");
			}

			if(mpInput->BecameTriggerd("LeftClick") || mbPadUiConfirmPressed)
			{
				mpInit->mpDeathMenu->OnMouseDown(eMButton_Left);
				mpInput->BecameTriggerd("Interact");
			}
			if(mpInput->WasTriggerd("LeftClick") || mbPadUiConfirmReleased)
			{
				mpInit->mpDeathMenu->OnMouseUp(eMButton_Left);
			}

			cVector2f vPadCursor = GetGamepadCursorDelta(afTimeStep);
			if(mpInit->mbHasHaptics)
			{
				mpInit->mpDeathMenu->AddMousePos(mpLowLevelHaptic->GetRelativeVirtualMousePos() * mfMouseSensitivity + vPadCursor);
			}
			else
			{
				/// Mouse Movement
				cVector2f vRel = mpInput->GetMouse()->GetRelPosition();
				mpInit->mpDeathMenu->AddMousePos(vRel * mfMouseSensitivity + vPadCursor);
			}
		}
		///////////////////////////////////////
		// Death ////////////////////
		else if(mpPlayer->IsDead())
		{
			if(mpInput->BecameTriggerd("Escape") || mbPadUiBackPressed || mbPadUiConfirmPressed)
			{
				mpInit->mpMainMenu->SetActive(true);
			}
		}
		///////////////////////////////////////
		// Numerical panel ////////////////////
		else if(mpInit->mpNumericalPanel->IsActive())
		{
			if(mpInput->BecameTriggerd("Inventory") || mpInput->BecameTriggerd("Escape") || mbPadUiBackPressed)
			{
				mpInit->mpNumericalPanel->OnExit();
			}
			if(mpInput->BecameTriggerd("RightClick") || mbPadUiSecondaryPressed)
			{
				mpInit->mpNumericalPanel->OnExit();
			}

			if(mpInput->BecameTriggerd("LeftClick") || mbPadUiConfirmPressed)
			{
				mpInit->mpNumericalPanel->OnMouseDown(eMButton_Left);
				mpInput->BecameTriggerd("Interact");
			}
			if(mpInput->WasTriggerd("LeftClick") || mbPadUiConfirmReleased)
			{
				mpInit->mpNumericalPanel->OnMouseUp(eMButton_Left);
			}

			cVector2f vPadCursor = GetGamepadCursorDelta(afTimeStep);
			if(mpInit->mbHasHaptics)
			{
				mpInit->mpNumericalPanel->AddMousePos(mpLowLevelHaptic->GetRelativeVirtualMousePos() * mfMouseSensitivity + vPadCursor);
			}
			else
			{
				/// Mouse Movement
				cVector2f vRel = mpInput->GetMouse()->GetRelPosition();
				mpInit->mpNumericalPanel->AddMousePos(vRel * mfMouseSensitivity + vPadCursor);
			}
		}
		///////////////////////////////////////
		// Notebook ////////////////////
		else if(mpInit->mpNotebook->IsActive())
		{
			if(mpInput->BecameTriggerd("Inventory") || mpInput->BecameTriggerd("Escape") || mbPadUiBackPressed)
			{
				mpInit->mpNotebook->OnExit();
			}
			
			if(mpInput->BecameTriggerd("LeftClick") || mbPadUiConfirmPressed)
			{
				mpInit->mpNotebook->OnMouseDown(eMButton_Left);

				mpInput->BecameTriggerd("Interact");
			}

			if(mpInput->BecameTriggerd("NoteBook"))
			{
				mpInit->mpNotebook->OnExit();
			}
			if(mpInput->BecameTriggerd("PersonalNotes"))
			{
				cStateMachine *pStateMachine = mpInit->mpNotebook->GetStateMachine();
				if(pStateMachine->CurrentState()->GetId() == eNotebookState_TaskList)
				{
					pStateMachine->ChangeState(eNotebookState_Front);
					mpInit->mpNotebook->OnExit();
				}
				else
				{
					pStateMachine->ChangeState(eNotebookState_TaskList);
				}
			}
			
			cVector2f vPadCursor = GetGamepadCursorDelta(afTimeStep);
			if(mpInit->mbHasHaptics)
			{
				mpInit->mpNotebook->AddMousePos(mpLowLevelHaptic->GetRelativeVirtualMousePos() * mfMouseSensitivity + vPadCursor);
			}
			else
			{
				/// Mouse Movement
				cVector2f vRel = mpInput->GetMouse()->GetRelPosition();
				mpInit->mpNotebook->AddMousePos(vRel * mfMouseSensitivity + vPadCursor);
			}
		}
		///////////////////////////////////////
		// Inventory ////////////////////
		else if(mpInit->mpInventory->IsActive())
		{
			////////////////////////////
			//Normal Input
			if(mpInput->BecameTriggerd("Inventory") || mpInput->BecameTriggerd("Escape") || mbPadUiBackPressed)
			{
				mpInit->mpInventory->OnInventoryDown();
			}
			
			if(mpInput->BecameTriggerd("LeftClick") || mbPadUiConfirmPressed)
			{
				mpInit->mpInventory->OnMouseDown(eMButton_Left);

				mpInput->BecameTriggerd("Interact");
			}
			
			if(mpInput->DoubleTriggerd("LeftClick",0.2f) || mbPadUiConfirmDoubleClick)
			{
				mpInit->mpInventory->OnDoubleClick(eMButton_Left);
			}
			if(mpInput->WasTriggerd("LeftClick") || mbPadUiConfirmReleased)
			{
				mpInit->mpInventory->OnMouseUp(eMButton_Left);
			}

				
			if(mpInput->BecameTriggerd("RightClick") || mbPadUiSecondaryPressed)
			{
				mpInit->mpInventory->OnMouseDown(eMButton_Right);
				
				mpInput->BecameTriggerd("Examine");
			}
			if(mpInput->WasTriggerd("RightClick") || mbPadUiSecondaryReleased)
			{
				mpInit->mpInventory->OnMouseUp(eMButton_Right);
			}
			
			//////////////////////////////
			//Short cut keys
			if(mpInput->BecameTriggerd("One")) mpInit->mpInventory->OnShortcutDown(0);
			if(mpInput->BecameTriggerd("Two")) mpInit->mpInventory->OnShortcutDown(1);
			if(mpInput->BecameTriggerd("Three")) mpInit->mpInventory->OnShortcutDown(2);
			if(mpInput->BecameTriggerd("Four")) mpInit->mpInventory->OnShortcutDown(3);
			if(mpInput->BecameTriggerd("Five")) mpInit->mpInventory->OnShortcutDown(4);
			if(mpInput->BecameTriggerd("Six")) mpInit->mpInventory->OnShortcutDown(5);
			if(mpInput->BecameTriggerd("Seven")) mpInit->mpInventory->OnShortcutDown(6);
			if(mpInput->BecameTriggerd("Eight")) mpInit->mpInventory->OnShortcutDown(7);
			if(mpInput->BecameTriggerd("Nine")) mpInit->mpInventory->OnShortcutDown(8);
			
			cVector2f vPadCursor = GetGamepadCursorDelta(afTimeStep);
			if(mpInit->mbHasHaptics)
			{
				cVector2f vRel = mpLowLevelHaptic->GetRelativeVirtualMousePos();
				mpInit->mpInventory->AddMousePos(vRel * mfMouseSensitivity + vPadCursor);
			}
			else
			{
				/// Mouse Movement
				cVector2f vRel = mpInput->GetMouse()->GetRelPosition();
				mpInit->mpInventory->AddMousePos(vRel * mfMouseSensitivity + vPadCursor);
			}
		}
		else 
		{
			bPlayerStateIsActive = true;

			if(mpInput->BecameTriggerd("Escape"))
			{
				mpInit->mpMainMenu->SetActive(true);
			}
			if(mpInput->BecameTriggerd("Hit"))
			{
				mpInit->mpPlayer->Damage(20,ePlayerDamageType_BloodSplash);
			}
			/*if(mpInput->BecameTriggerd("Log"))
			{
				mpInit->mpGame->GetPhysics()->SetDebugLog(!mpInit->mpGame->GetPhysics()->GetDebugLog());
			}*/
			if(mpInput->BecameTriggerd("Taunt"))
			{
				for(int i=0;i<10; ++i)
					mpInit->mpGame->GetSound()->GetSoundHandler()->PlayGui("gui_notebook_add_note1",
																		false,0.01f);
				/*cVector3f vPos = mpInit->mpPlayer->GetCharacterBody()->GetPosition();
				cSoundEntity *pSound = mpInit->mpGame->GetScene()->GetWorld3D()->CreateSoundEntity("Taunt","interact_homer",true);
                if(pSound)
				{
					pSound->SetPosition(vPos);
				}*/
			}
			
			if(mpPlayer->IsActive() || mpPlayer->GetState() == ePlayerState_Message)
			{
				if(mpPlayer->IsActive())
				{
					if(mpInput->BecameTriggerd("Inventory"))
					{
						mpPlayer->StartInventory();
					}

					// When holding a grabbed object, D-Pad Up/Down adjusts grab distance via
					// WheelUp/WheelDown; suppress Notebook/PersonalNotes only if that action
					// shares the same gamepad trigger during Grab state.
					bool bInGrabState = (mpPlayer->GetState() == ePlayerState_Grab);
					if(mpInput->BecameTriggerd("NoteBook"))
					{
						iAction *pNbSec = mpInput->GetSecondaryAction("NoteBook");
						iAction *pWuSec = mpInput->GetSecondaryAction("WheelUp");
						bool bSharedWithWheel = bInGrabState && pNbSec && pWuSec &&
							pNbSec->IsTriggerd() && pNbSec->GetInputName() == pWuSec->GetInputName();
						if(!bSharedWithWheel)
							mpInit->mpNotebook->SetActive(true);
					}
					if(mpInput->BecameTriggerd("PersonalNotes"))
					{
						iAction *pPnSec = mpInput->GetSecondaryAction("PersonalNotes");
						iAction *pWdSec = mpInput->GetSecondaryAction("WheelDown");
						bool bSharedWithWheel = bInGrabState && pPnSec && pWdSec &&
							pPnSec->IsTriggerd() && pPnSec->GetInputName() == pWdSec->GetInputName();
						if(!bSharedWithWheel)
						{
							mpInit->mpNotebook->SetActive(true);
							mpInit->mpNotebook->GetStateMachine()->ChangeState(eNotebookState_TaskList);
						}
					}
	                
					if(mpInput->BecameTriggerd("Flashlight"))
					{
						mpPlayer->StartFlashLightButton();
					}

					if(mpInput->BecameTriggerd("GlowStick"))
					{
						mpPlayer->StartGlowStickButton();
					}

					///////////////////////////////////////
					// Player Movement ////////////////////
					iGamepad *pGamepad = mpInput->GetGamepad();
					float fPadMoveX = (pGamepad && pGamepad->IsConnected()) ? pGamepad->GetAxisValue(eGamepadAxis_LeftX) : 0.0f;
					float fPadMoveY = (pGamepad && pGamepad->IsConnected()) ? -pGamepad->GetAxisValue(eGamepadAxis_LeftY) : 0.0f;

					float fMoveForward = 0.0f;
					if(mpInput->IsTriggerd("Forward"))
						fMoveForward = 1.0f;
					else if(mpInput->IsTriggerd("Backward"))
						fMoveForward = -1.0f;
					else if(fPadMoveY != 0.0f)
						fMoveForward = fPadMoveY;
					mpPlayer->MoveForwards(fMoveForward, afTimeStep);

					float fMoveSideways = 0.0f;
					if(mpInput->IsTriggerd("Left"))
						fMoveSideways = -1.0f;
					else if(mpInput->IsTriggerd("Right"))
						fMoveSideways = 1.0f;
					else if(fPadMoveX != 0.0f)
						fMoveSideways = fPadMoveX;
					mpPlayer->MoveSideways(fMoveSideways, afTimeStep);

					if(mpInput->IsTriggerd("LeanLeft"))
					{
						mpPlayer->Lean(-1,afTimeStep);
					}
					else if(mpInput->IsTriggerd("LeanRight"))
					{
						mpPlayer->Lean(1,afTimeStep);
					}
					

					if(mpInput->BecameTriggerd("Jump"))
					{
						mpPlayer->Jump();
					}
					if(mpInput->IsTriggerd("Jump"))
					{
						mpPlayer->SetJumpButtonDown(true);
					}
					
					// Support both classic hold-to-run and ergonomic console L3 click-to-sprint:
					// when Run is triggered by L3 (LeftStick click) while moving, latch sprint
					// on until the player stops moving or clicks L3 again.
					iAction *pRunSec = mpInput->GetSecondaryAction("Run");
					bool bRunSecIsL3 = (pRunSec != NULL && pRunSec->GetInputType() == "GamepadButton" &&
						static_cast<cActionGamepadButton*>(pRunSec)->GetButton() == eGamepadButton_LeftStick);
					bool bStickMoving = (fPadMoveX * fPadMoveX + fPadMoveY * fPadMoveY) > 0.04f;

					if(mpInput->BecameTriggerd("Run"))
					{
						if(bRunSecIsL3 && pRunSec->IsTriggerd())
						{
							if(mbGamepadSprintLatched)
							{
								mbGamepadSprintLatched = false;
								mpPlayer->StopRun();
							}
							else
							{
								mbGamepadSprintLatched = bStickMoving;
								mpPlayer->StartRun();
							}
						}
						else
						{
							mbGamepadSprintLatched = false;
							mpPlayer->StartRun();
						}
					}
					if(mpInput->WasTriggerd("Run"))
					{
						if(!mbGamepadSprintLatched)
						{
							mpPlayer->StopRun();
						}
					}
					if(mbGamepadSprintLatched && !bStickMoving)
					{
						mbGamepadSprintLatched = false;
						if(!mpInput->IsTriggerd("Run"))
							mpPlayer->StopRun();
					}

					if(mpInput->BecameTriggerd("Crouch"))
					{
						mpPlayer->StartCrouch();
					}
					if(GetToggleCrouch())
					{
						if(mpInput->WasTriggerd("Crouch"))	mpPlayer->StopCrouch();	
					}
					else
					{
						if(mpInput->IsTriggerd("Crouch")==false) mpPlayer->StopCrouch();	
					}

					if(mpInput->BecameTriggerd("InteractMode"))
					{
						if(mpInit->mbHasHaptics==false)
						{
							mpPlayer->StartInteractMode();
						}
						else
						{
							//DO nothing for the time being.
						}
					}
					
					//Get the mouse pos and convert it to 0 - 1, then blend in analog gamepad look.
					if(mpInit->mbHasHaptics==false)
					{
						cVector2f vRel = mpInput->GetMouse()->GetRelPosition();
						vRel /= mpLowLevelGraphics->GetVirtualSize();

						float fYawDelta = vRel.x * mfMouseSensitivity;
						float fPitchDelta = vRel.y * mfMouseSensitivity;

						if(pGamepad && pGamepad->IsConnected())
						{
							float fLookX = ApplyStickCurve(pGamepad->GetAxisValue(eGamepadAxis_RightX));
							float fLookY = ApplyStickCurve(pGamepad->GetAxisValue(eGamepadAxis_RightY));
							if(fLookX != 0.0f || fLookY != 0.0f)
							{
								const float kGamepadLookSpeed = 0.65f;
								float fPadYaw = fLookX * afTimeStep * mfGamepadSensitivity * kGamepadLookSpeed;
								float fPadPitch = fLookY * afTimeStep * mfGamepadSensitivity * kGamepadLookSpeed;

								// cPlayer::AddPitch applies mbInvertMouseY in camera-look states.
								// Flip gamepad pitch when mbInvertGamepadY differs from mbInvertMouseY
								// so gamepad Y-inversion works independently without inverting physics
								// dragging or InteractMode crosshair movement.
								ePlayerState curState = mpPlayer->GetState();
								bool bCameraPitchInverted =
									(curState != ePlayerState_Move &&
									 curState != ePlayerState_Grab &&
									 curState != ePlayerState_Push &&
									 ((curState != ePlayerState_InteractMode && curState != ePlayerState_UseItem) ||
									  mpInput->IsTriggerd("LookMode")));
								if(bCameraPitchInverted && (mbInvertGamepadY != mbInvertMouseY))
									fPadPitch = -fPadPitch;

								fYawDelta += fPadYaw;
								fPitchDelta += fPadPitch;
							}
						}

						mpPlayer->AddYaw(fYawDelta);
						mpPlayer->AddPitch(fPitchDelta);
					}
				}

				///////////////////////////////////////
				// Player Interaction /////////////////
				if(	mpInput->BecameTriggerd("Interact"))
				{
					mpPlayer->StartInteract();
					mpInput->BecameTriggerd("LeftClick");
				}
				if(	mpInput->WasTriggerd("Interact"))
				{
					mpPlayer->StopInteract();
				}
				if(	mpInput->BecameTriggerd("Examine"))
				{
					mpPlayer->StartExamine();
				}
				if(mpInput->WasTriggerd("Examine"))
				{
					mpPlayer->StopExamine();
				}
				if(mpInput->BecameTriggerd("Holster"))
				{
					mpPlayer->StartHolster();
				}

				if(mpPlayer->IsActive())
				{
					if(mpInput->BecameTriggerd("One")) mpPlayer->StartInventoryShortCut(0);
					if(mpInput->BecameTriggerd("Two")) mpPlayer->StartInventoryShortCut(1);
					if(mpInput->BecameTriggerd("Three")) mpPlayer->StartInventoryShortCut(2);
					if(mpInput->BecameTriggerd("Four")) mpPlayer->StartInventoryShortCut(3);
					if(mpInput->BecameTriggerd("Five")) mpPlayer->StartInventoryShortCut(4);
					if(mpInput->BecameTriggerd("Six")) mpPlayer->StartInventoryShortCut(5);
					if(mpInput->BecameTriggerd("Seven")) mpPlayer->StartInventoryShortCut(6);
					if(mpInput->BecameTriggerd("Eight")) mpPlayer->StartInventoryShortCut(7);
					if(mpInput->BecameTriggerd("Nine")) mpPlayer->StartInventoryShortCut(8);
				}
			}
		}
		if(mpInput->IsTriggerd("Jump")==false || bPlayerStateIsActive==false)
		{
			mpPlayer->SetJumpButtonDown(false);
		}
	}
}

//-----------------------------------------------------------------------

void cButtonHandler::Reset()
{

}

//-----------------------------------------------------------------------

void cButtonHandler::OnExit()
{
	// SAVE SETTINGS
	Log("  Saving to config\n");
	mpInit->mpConfig->SetFloat("Controls","MouseSensitivity",mfMouseSensitivity);
	mpInit->mpConfig->SetBool("Controls","InvertMouseY",mbInvertMouseY);
	mpInit->mpConfig->SetBool("Controls","ToggleCrouch",mbToggleCrouch);

	mpInit->mpConfig->SetFloat("Controls","GamepadSensitivity",mfGamepadSensitivity);
	mpInit->mpConfig->SetFloat("Controls","GamepadDeadzone",mfGamepadDeadzone);
	mpInit->mpConfig->SetBool("Controls","InvertGamepadY",mbInvertGamepadY);

	// SAVE KEYS
	Log("  Saving keys\n");
	for(int i=0; i< mlNumOfActions; ++i)
	{
		//Log(" Action %s\n",gvDefaultActions[i].msName.c_str());
		
		iAction *pAction = mpInput->GetAction(gvDefaultActions[i].msName);
		tString sType="", sVal="";
		TypeAndValFromAction(pAction,&sType,&sVal);

		//Log(" type %s val: %s\n",sType.c_str(),sVal.c_str());
		
		mpInit->mpConfig->SetString("Keys",gvDefaultActions[i].msName+"_Type",sType);
		mpInit->mpConfig->SetString("Keys",gvDefaultActions[i].msName+"_Val",sVal);
	}

	// SAVE GAMEPAD KEYS
	Log("  Saving gamepad keys\n");
	cButtonHandlerAction *pGPAction = &gvDefaultGamepadActions[0];
	while(pGPAction->msName != "")
	{
		if(pGPAction->mbConfig)
		{
			iAction *pAction = mpInput->GetSecondaryAction(pGPAction->msName);
			tString sType = "None", sVal = "-1";
			if(pAction)
			{
				TypeAndValFromAction(pAction, &sType, &sVal);
			}
			mpInit->mpConfig->SetString("GamepadKeys", pGPAction->msName+"_Type", sType);
			mpInit->mpConfig->SetString("GamepadKeys", pGPAction->msName+"_Val", sVal);
		}
		++pGPAction;
	}
}

//-----------------------------------------------------------------------

void cButtonHandler::ApplyGamepadSettings()
{
	if(mpInput && mpInput->GetGamepad())
	{
		mpInput->GetGamepad()->SetAxisDeadzone(mfGamepadDeadzone);
	}
}

//-----------------------------------------------------------------------

void cButtonHandler::SetDefaultKeys()
{
	cButtonHandlerAction *pBHAction = &gvDefaultActions[0];
	while(pBHAction->msName != "")
	{
		tString sName = pBHAction->msName;
		tString sType = pBHAction->msType;
		tString sVal = cString::ToString(pBHAction->mlVal);
		
		iAction *pAction = ActionFromTypeAndVal(sName, sType, sVal);
		
		if(pAction)
		{
			mpInput->DestroyAction(sName);
			mpInput->AddAction(pAction);
		}
		else
		{
			Warning("Couldn't create action from '%s' and %d\n",pBHAction->msType.c_str(),
																	pBHAction->mlVal);
		}

		++pBHAction;
	}
}

//-----------------------------------------------------------------------

void cButtonHandler::SetDefaultGamepadKeys()
{
	cButtonHandlerAction *pGPAction = &gvDefaultGamepadActions[0];
	while(pGPAction->msName != "")
	{
		tString sName = pGPAction->msName;
		mpInput->DestroySecondaryAction(sName);

		if(pGPAction->msType != "" && pGPAction->msType != "None")
		{
			iAction *pAction = ActionFromTypeAndVal(sName, pGPAction->msType, cString::ToString(pGPAction->mlVal));
			if(pAction)
			{
				mpInput->AddSecondaryAction(pAction);
			}
		}

		++pGPAction;
	}
}

//-----------------------------------------------------------------------

tString cButtonHandler::GetActionName(const tString &asInputName,const tString &asSkipAction)
{
	cButtonHandlerAction *pBHAction = &gvDefaultActions[0];
	while(pBHAction->msName != "")
	{
		tString sName = pBHAction->msName;
		tString sType = pBHAction->msType;
		tString sVal = cString::ToString(pBHAction->mlVal);

		iAction *pAction = mpInput->GetAction(sName);
		
		if(asSkipAction != sName && pAction && pAction->GetInputName() == asInputName) return sName;

		//If at last player action, skip the rest.
		if(sName == gsLastPlayerAction) return "";

		++pBHAction;
	}

	return "";
}

//-----------------------------------------------------------------------

tString cButtonHandler::GetGamepadActionName(const tString &asInputName,const tString &asSkipAction)
{
	cButtonHandlerAction *pGPAction = &gvDefaultGamepadActions[0];
	while(pGPAction->msName != "")
	{
		tString sName = pGPAction->msName;
		if(pGPAction->mbConfig)
		{
			iAction *pAction = mpInput->GetSecondaryAction(sName);
			if(asSkipAction != sName && pAction && pAction->GetInputName() == asInputName)
				return sName;
		}
		if(sName == gsLastPlayerAction) return "";
		++pGPAction;
	}
	return "";
}

//-----------------------------------------------------------------------

//////////////////////////////////////////////////////////////////////////
// PRIVATE METHODS
//////////////////////////////////////////////////////////////////////////

//-----------------------------------------------------------------------

void cButtonHandler::UpdateGamepadUiState(float afTimeStep)
{
	iGamepad *pGamepad = mpInput ? mpInput->GetGamepad() : NULL;
	bool bConnected = (pGamepad != NULL && pGamepad->IsConnected());

	bool bConfirmNow = bConnected &&
		(pGamepad->ButtonIsDown(eGamepadButton_A) || pGamepad->ButtonIsDown(eGamepadButton_RightTrigger));
	bool bSecondaryNow = bConnected &&
		(pGamepad->ButtonIsDown(eGamepadButton_X) || pGamepad->ButtonIsDown(eGamepadButton_LeftTrigger));
	bool bBackNow = bConnected && pGamepad->ButtonIsDown(eGamepadButton_B);

	mbPadUiConfirmPressed  = (!mbPadUiConfirmDown && bConfirmNow);
	mbPadUiConfirmReleased = (mbPadUiConfirmDown && !bConfirmNow);
	mbPadUiConfirmDown     = bConfirmNow;

	mbPadUiConfirmDoubleClick = false;
	if(mfPadUiConfirmDoubleTimer >= 0.0f)
	{
		mfPadUiConfirmDoubleTimer += afTimeStep;
		if(mfPadUiConfirmDoubleTimer > 0.25f)
			mfPadUiConfirmDoubleTimer = -1.0f;
	}
	if(mbPadUiConfirmPressed)
	{
		if(mfPadUiConfirmDoubleTimer >= 0.0f && mfPadUiConfirmDoubleTimer <= 0.25f)
		{
			mbPadUiConfirmDoubleClick = true;
			mfPadUiConfirmDoubleTimer = -1.0f;
		}
		else
		{
			mfPadUiConfirmDoubleTimer = 0.0f;
		}
	}

	mbPadUiSecondaryPressed  = (!mbPadUiSecondaryDown && bSecondaryNow);
	mbPadUiSecondaryReleased = (mbPadUiSecondaryDown && !bSecondaryNow);
	mbPadUiSecondaryDown     = bSecondaryNow;

	mbPadUiBackPressed = (!mbPadUiBackDown && bBackNow);
	mbPadUiBackDown    = bBackNow;
}

//-----------------------------------------------------------------------

cVector2f cButtonHandler::GetGamepadCursorDelta(float afTimeStep)
{
	iGamepad *pGamepad = mpInput ? mpInput->GetGamepad() : NULL;
	if(pGamepad == NULL || !pGamepad->IsConnected())
		return cVector2f(0.0f, 0.0f);

	float fX = pGamepad->GetAxisValue(eGamepadAxis_LeftX);
	float fY = pGamepad->GetAxisValue(eGamepadAxis_LeftY);

	// Allow either thumbstick to steer UI cursors (menus, inventory, notebook, keypad).
	float fRX = pGamepad->GetAxisValue(eGamepadAxis_RightX);
	float fRY = pGamepad->GetAxisValue(eGamepadAxis_RightY);
	if((fRX * fRX + fRY * fRY) > (fX * fX + fY * fY))
	{
		fX = fRX;
		fY = fRY;
	}

	// Also allow D-Pad to move the virtual cursor cleanly.
	if(fX == 0.0f && fY == 0.0f)
	{
		if(pGamepad->ButtonIsDown(eGamepadButton_DPadLeft))  fX -= 0.75f;
		if(pGamepad->ButtonIsDown(eGamepadButton_DPadRight)) fX += 0.75f;
		if(pGamepad->ButtonIsDown(eGamepadButton_DPadUp))    fY -= 0.75f;
		if(pGamepad->ButtonIsDown(eGamepadButton_DPadDown))  fY += 0.75f;
	}

	if(fX == 0.0f && fY == 0.0f)
		return cVector2f(0.0f, 0.0f);

	const float kVirtualCursorSpeed = 520.0f;
	return cVector2f(ApplyStickCurve(fX), ApplyStickCurve(fY)) * (kVirtualCursorSpeed * afTimeStep);
}

//-----------------------------------------------------------------------

iAction* cButtonHandler::ActionFromTypeAndVal(const tString& asName,const tString& asType, const tString& asVal)
{
	//Log("Action %s from %s\n",asName.c_str(),asType.c_str());

	if(asType == "Keyboard")
	{
		return hplNew( cActionKeyboard, (asName,mpInit->mpGame->GetInput(),(eKey)cString::ToInt(asVal.c_str(),0)) );
	}
	else if(asType == "MouseButton" || asType == "HapticDeviceButton")
	{
		if(mpInit->mbHasHaptics && asName != "MouseClick")
		{
			int lNum = cString::ToInt(asVal.c_str(),0);
			if(lNum==2)lNum = 2; 
			else if(lNum==1)lNum = 1;
			return hplNew( cActionHaptic, (asName,mpInit->mpGame->GetHaptic(),lNum) );
		}
		else
		{
			return hplNew( cActionMouseButton, (asName,mpInit->mpGame->GetInput(),(eMButton)cString::ToInt(asVal.c_str(),0)) );
		}
	}
	else if(asType == "GamepadButton")
	{
		int lButton = cString::ToInt(asVal.c_str(), -1);
		if(lButton >= 0 && lButton < eGamepadButton_LastEnum)
		{
			return hplNew( cActionGamepadButton, (asName, mpInit->mpGame->GetInput(), (eGamepadButton)lButton) );
		}
	}

	return NULL;
}

//-----------------------------------------------------------------------

void cButtonHandler::TypeAndValFromAction(iAction *apAction, tString *apType, tString *apVal)
{
	if(apAction)
	{
		*apType = apAction->GetInputType();

		if(apAction->GetInputType() == "Keyboard")
		{
			cActionKeyboard *pKeyAction = static_cast<cActionKeyboard*>(apAction);
			*apVal = cString::ToString((int)pKeyAction->GetKey() | (int)pKeyAction->GetModifier());
		}
		else if(apAction->GetInputType() == "MouseButton" ||
				apAction->GetInputType() == "HapticDeviceButton")
		{
			if(mpInit->mbHasHaptics && apAction->GetName() != "MouseClick")
			{
				cActionHaptic *pHapticAction = static_cast<cActionHaptic*>(apAction);
				*apVal = cString::ToString(pHapticAction->GetButton());
				if(*apVal=="2")*apVal = "2"; 
				else if(*apVal=="1")*apVal = "1";
			}
			else
			{
				cActionMouseButton *pMouseAction = static_cast<cActionMouseButton*>(apAction);
				*apVal = cString::ToString((int)pMouseAction->GetButton());
			}
		}
		else if(apAction->GetInputType() == "GamepadButton")
		{
			cActionGamepadButton *pGamepadAction = static_cast<cActionGamepadButton*>(apAction);
			*apVal = cString::ToString((int)pGamepadAction->GetButton());
		}
	}
	else
	{
		*apVal = "";
		*apType = "";
	}
}

//-----------------------------------------------------------------------
