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
#include "Input/Input.h"
#include "System/LowLevelSystem.h"
#include "Input/Mouse.h"
#include "Input/Keyboard.h"
#include "Input/Gamepad.h"
#include "Input/LowLevelInput.h"
#include "Input/Action.h"
#include "Input/ActionKeyboard.h"
#include "Input/ActionMouseButton.h"
#include "Input/ActionGamepadButton.h"


namespace hpl
{
	//////////////////////////////////////////////////////////////////////////
	// CONSTRUCTORS
	//////////////////////////////////////////////////////////////////////////

	//-----------------------------------------------------------------------

	cInput::cInput(iLowLevelInput *apLowLevelInput) : iUpdateable("HPL_Input")
	{
		mpLowLevelInput = apLowLevelInput;

		mpKeyboard = mpLowLevelInput->CreateKeyboard();
		mpMouse = mpLowLevelInput->CreateMouse();
		mpGamepad = mpLowLevelInput->CreateGamepad();

		mlstInputDevices.push_back(mpMouse);
		mlstInputDevices.push_back(mpKeyboard);
		if(mpGamepad) mlstInputDevices.push_back(mpGamepad);
	}

	//-----------------------------------------------------------------------

	cInput::~cInput()
	{
		Log("Exiting Input Module\n");
		Log("--------------------------------------------------------\n");

		STLMapDeleteAll(m_mapActions);
		STLMapDeleteAll(m_mapSecondaryActions);

		if(mpKeyboard)hplDelete(mpKeyboard);
		if(mpMouse)hplDelete(mpMouse);
		if(mpGamepad)hplDelete(mpGamepad);

		Log("--------------------------------------------------------\n\n");
	}

	//-----------------------------------------------------------------------

	//////////////////////////////////////////////////////////////////////////
	// PUBLIC METHODS
	//////////////////////////////////////////////////////////////////////////

	//-----------------------------------------------------------------------

	void cInput::Update(float afTimeStep)
	{
		mpLowLevelInput->BeginInputUpdate();

		for(tInputDeviceListIt it = mlstInputDevices.begin(); it!= mlstInputDevices.end();++it)
		{
			(*it)->Update();
		}

		mpLowLevelInput->EndInputUpdate();

		for(tActionMapIt it = m_mapActions.begin(); it!= m_mapActions.end();++it)
		{
			it->second->Update(afTimeStep);
		}
		for(tActionMapIt it = m_mapSecondaryActions.begin(); it!= m_mapSecondaryActions.end();++it)
		{
			it->second->Update(afTimeStep);
		}
	}

	//-----------------------------------------------------------------------

	void cInput::AddAction(iAction *apAction)
	{
		tString sName = apAction->GetName();
		tActionMap::value_type val = tActionMap::value_type(sName,apAction);
		m_mapActions.insert(val);
	}

	//-----------------------------------------------------------------------

	void cInput::AddSecondaryAction(iAction *apAction)
	{
		if(apAction == NULL) return;
		tString sName = apAction->GetName();
		DestroySecondaryAction(sName);
		m_mapSecondaryActions.insert(tActionMap::value_type(sName, apAction));
	}

	//-----------------------------------------------------------------------

	bool cInput::IsTriggerd(tString asName)
	{
		iAction *pAction = GetAction(asName);
		iAction *pSecondary = GetSecondaryAction(asName);
		if(pAction && pAction->IsTriggerd()) return true;
		if(pSecondary && pSecondary->IsTriggerd()) return true;
		return false;
	}

	//-----------------------------------------------------------------------

	bool cInput::WasTriggerd(tString asName)
	{
		iAction *pAction = GetAction(asName);
		iAction *pSecondary = GetSecondaryAction(asName);
		bool bPrimary = pAction ? pAction->WasTriggerd() : false;
		bool bSecondary = pSecondary ? pSecondary->WasTriggerd() : false;
		return bPrimary || bSecondary;
	}

	//-----------------------------------------------------------------------

	bool cInput::BecameTriggerd(tString asName)
	{
		iAction *pAction = GetAction(asName);
		iAction *pSecondary = GetSecondaryAction(asName);
		bool bPrimary = pAction ? pAction->BecameTriggerd() : false;
		bool bSecondary = pSecondary ? pSecondary->BecameTriggerd() : false;
		return bPrimary || bSecondary;
	}

	//-----------------------------------------------------------------------

	bool cInput::DoubleTriggerd(tString asName, float afLimit)
	{
		iAction *pAction = GetAction(asName);
		iAction *pSecondary = GetSecondaryAction(asName);
		bool bPrimary = pAction ? pAction->DoubleTriggerd(afLimit) : false;
		bool bSecondary = pSecondary ? pSecondary->DoubleTriggerd(afLimit) : false;
		return bPrimary || bSecondary;
	}

	//-----------------------------------------------------------------------

	iKeyboard* cInput::GetKeyboard()
	{
		return mpKeyboard;
	}

	//-----------------------------------------------------------------------

	iMouse* cInput::GetMouse()
	{
		return mpMouse;
	}

	//-----------------------------------------------------------------------

	iGamepad* cInput::GetGamepad()
	{
		return mpGamepad;
	}

	//-----------------------------------------------------------------------

	iAction* cInput::GetAction(tString asName)
	{
		tActionMapIt it = m_mapActions.find(asName);
		if(it==m_mapActions.end())return NULL;

		return it->second;
	}

	//-----------------------------------------------------------------------

	iAction* cInput::GetSecondaryAction(tString asName)
	{
		tActionMapIt it = m_mapSecondaryActions.find(asName);
		if(it==m_mapSecondaryActions.end())return NULL;

		return it->second;
	}

	//-----------------------------------------------------------------------

	void cInput::DestroyAction(tString asName)
	{
		iAction *pOldAction = GetAction(asName);
		if(pOldAction) hplDelete(pOldAction);
		m_mapActions.erase(asName);
	}

	//-----------------------------------------------------------------------

	void cInput::DestroySecondaryAction(tString asName)
	{
		iAction *pOldAction = GetSecondaryAction(asName);
		if(pOldAction) hplDelete(pOldAction);
		m_mapSecondaryActions.erase(asName);
	}

	//-----------------------------------------------------------------------

	bool cInput::CheckForInput()
	{
		//////////////////////
		//Keyboard
		for(int i=0; i< eKey_LastEnum; ++i)
		{
			if(mpKeyboard->KeyIsDown((eKey)i)) return true;
		}

		//////////////////////
		//Mouse
		for(int i=0; i< eMButton_LastEnum; ++i)
		{
			if(mpMouse->ButtonIsDown((eMButton)i)) return true;
		}

		//////////////////////
		//Gamepad
		if(mpGamepad && mpGamepad->IsConnected())
		{
			for(int i=0; i< eGamepadButton_LastEnum; ++i)
			{
				if(mpGamepad->ButtonIsDown((eGamepadButton)i)) return true;
			}
		}

		return false;
	}

	//-----------------------------------------------------------------------

	iAction* cInput::InputToAction(const tString &asName)
	{
		iAction *pAction=NULL;

		//////////////////////
		//Keyboard
		for(int i=0; i< eKey_LastEnum; ++i)
		{
			if(mpKeyboard->KeyIsDown((eKey)i))
			{
				pAction = hplNew( cActionKeyboard, (asName,this,(eKey)i));
				break;
			}
		}

		//////////////////////
		//Mouse
		if(pAction==NULL)
		{
			for(int i=0; i< eMButton_LastEnum; ++i)
			{
				if(mpMouse->ButtonIsDown((eMButton)i))
				{
					pAction = hplNew( cActionMouseButton, (asName,this,(eMButton)i));
					break;
				}
			}
		}

		//////////////////////
		//Gamepad
		if(pAction==NULL && mpGamepad && mpGamepad->IsConnected())
		{
			for(int i=0; i< eGamepadButton_LastEnum; ++i)
			{
				if(mpGamepad->ButtonIsDown((eGamepadButton)i))
				{
					pAction = hplNew( cActionGamepadButton, (asName,this,(eGamepadButton)i));
					break;
				}
			}
		}

		if(pAction)
		{
			iAction *pOldAction = GetAction(asName);
			if(pOldAction) hplDelete(pOldAction);

			m_mapActions.erase(asName);

			AddAction(pAction);
		}

		return pAction;
	}

	//-----------------------------------------------------------------------

	iAction* cInput::GamepadInputToSecondaryAction(const tString &asName)
	{
		if(mpGamepad == NULL || mpGamepad->IsConnected() == false) return NULL;

		iAction *pAction = NULL;
		for(int i = 0; i < eGamepadButton_LastEnum; ++i)
		{
			if(mpGamepad->ButtonIsDown((eGamepadButton)i))
			{
				pAction = hplNew( cActionGamepadButton, (asName, this, (eGamepadButton)i));
				break;
			}
		}

		if(pAction)
		{
			AddSecondaryAction(pAction);
		}

		return pAction;
	}

	//-----------------------------------------------------------------------

}
