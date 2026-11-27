#include "argon_tas.h"

#include <base/io.h>
#include <base/math.h>
#include <base/str.h>
#include <base/time.h>
#include <engine/graphics.h>
#include <engine/shared/config.h>
#include <engine/shared/linereader.h>
#include <engine/storage.h>
#include <engine/textrender.h>
#include <game/client/components/argon.h>
#include <game/client/components/chat.h>
#include <game/client/components/controls.h>
#include <game/client/gameclient.h>

#include <algorithm>
#include <cmath>
#include <cstdio>

CArgonTas::CArgonTas()
{
}

void CArgonTas::Init(CGameClient *pGameClient, CArgon *pArgon)
{
	m_pGameClient = pGameClient;
	m_pArgon = pArgon;
	RefreshRecords();
}

void CArgonTas::Notify(const char *pMsg)
{
	if(m_pArgon)
		m_pArgon->Notify(pMsg, ColorRGBA(0.3f, 0.85f, 1.0f, 1.0f), "TAS");
	else if(m_pGameClient)
	{
		char aBuf[256];
		str_format(aBuf, sizeof(aBuf), "[TAS] %s", pMsg);
		m_pGameClient->m_Chat.Echo(aBuf);
	}
}

void CArgonTas::SendChatCommand(const char *pCmd)
{
	if(m_pGameClient)
		m_pGameClient->m_Chat.SendChat(0, pCmd);
}

int CArgonTas::TotalTicks(int Part) const
{
	if(Part >= 0 && Part < MAX_TAS_PARTS)
		return (int)m_aParts[Part].size();

	int MaxTicks = 0;
	for(int p = 0; p < MAX_TAS_PARTS; ++p)
		MaxTicks = std::max(MaxTicks, (int)m_aParts[p].size());
	return MaxTicks;
}

void CArgonTas::OnReset()
{
	m_State = TAS_STATE_IDLE;
	m_Paused = false;
	m_CurrentTick = 0;
	m_WasInFreeze = false;
	m_WasAlive = true;
	g_Config.m_ClArgonTasRecording = 0;
	g_Config.m_ClArgonTasPaused = 0;
}

void CArgonTas::StartRecording()
{
	if(m_State == TAS_STATE_RECORDING)
		return;

	m_State = TAS_STATE_RECORDING;
	m_Paused = false;
	g_Config.m_ClArgonTasRecording = 1;
	g_Config.m_ClArgonTasPaused = 0;

	if(g_Config.m_ClArgonTasAutoShowall)
		SendChatCommand("/showall");

	if(g_Config.m_ClArgonTasGodEnabled)
		ApplyGodMode();

	char aBuf[128];
	str_format(aBuf, sizeof(aBuf), "Recording STARTED (Part %d, Tick %d)", m_CurrentPart + 1, m_CurrentTick);
	Notify(aBuf);
}

void CArgonTas::StopRecording()
{
	if(m_State != TAS_STATE_RECORDING)
		return;

	m_State = TAS_STATE_IDLE;
	m_Paused = false;
	g_Config.m_ClArgonTasRecording = 0;
	g_Config.m_ClArgonTasPaused = 0;

	char aBuf[128];
	str_format(aBuf, sizeof(aBuf), "Recording STOPPED (%d ticks saved in Part %d)", (int)m_aParts[m_CurrentPart].size(), m_CurrentPart + 1);
	Notify(aBuf);
}

void CArgonTas::ToggleRecord()
{
	if(m_State == TAS_STATE_RECORDING)
		StopRecording();
	else
		StartRecording();
}

void CArgonTas::StartPlayback()
{
	int Total = TotalTicks();
	if(Total <= 0)
	{
		Notify("No recorded frames to play!");
		return;
	}

	m_State = TAS_STATE_PLAYBACK;
	m_Paused = false;
	m_CurrentTick = 0;
	g_Config.m_ClArgonTasRecording = 0;
	g_Config.m_ClArgonTasPaused = 0;

	char aBuf[128];
	str_format(aBuf, sizeof(aBuf), "Playback STARTED (%d total ticks)", Total);
	Notify(aBuf);
}

void CArgonTas::StopPlayback()
{
	if(m_State != TAS_STATE_PLAYBACK)
		return;

	m_State = TAS_STATE_IDLE;
	m_Paused = false;
	g_Config.m_ClArgonTasPaused = 0;
	Notify("Playback STOPPED");
}

void CArgonTas::TogglePlay()
{
	if(m_State == TAS_STATE_PLAYBACK)
		StopPlayback();
	else
		StartPlayback();
}

void CArgonTas::TogglePause()
{
	m_Paused = !m_Paused;
	g_Config.m_ClArgonTasPaused = m_Paused ? 1 : 0;

	char aBuf[64];
	str_format(aBuf, sizeof(aBuf), "TAS: %s (Tick %d)", m_Paused ? "PAUSED" : "RESUMED", m_CurrentTick);
	Notify(aBuf);
}

void CArgonTas::ResetSection()
{
	int64_t Now = time_get();
	int64_t DelayFreq = (time_freq() * g_Config.m_ClArgonTasResetDelay) / 1000;
	if(Now - m_LastResetTime < DelayFreq)
		return;
	m_LastResetTime = Now;

	SendChatCommand("/kill");

	if(m_State == TAS_STATE_RECORDING)
	{
		Rewind(g_Config.m_ClArgonTasRewindTicks);
	}
	else
	{
		m_CurrentTick = 0;
	}
	Notify("Section reset triggered");
}

void CArgonTas::Clear()
{
	for(int p = 0; p < MAX_TAS_PARTS; ++p)
		m_aParts[p].clear();
	m_CurrentTick = 0;
	m_State = TAS_STATE_IDLE;
	m_Paused = false;
	g_Config.m_ClArgonTasRecording = 0;
	g_Config.m_ClArgonTasPaused = 0;
	Notify("All recorded parts CLEARED");
}

void CArgonTas::SwapPart()
{
	m_CurrentPart = (m_CurrentPart + 1) % MAX_TAS_PARTS;
	g_Config.m_ClArgonTasCurrentPart = m_CurrentPart;

	char aBuf[64];
	str_format(aBuf, sizeof(aBuf), "Swapped to Part %d (%d ticks recorded)", m_CurrentPart + 1, (int)m_aParts[m_CurrentPart].size());
	Notify(aBuf);
}

void CArgonTas::Rewind(int Ticks)
{
	if(Ticks <= 0)
		return;

	m_CurrentTick = std::max(0, m_CurrentTick - Ticks);

	if(m_State == TAS_STATE_RECORDING)
	{
		if(m_CurrentPart >= 0 && m_CurrentPart < MAX_TAS_PARTS)
		{
			if(m_CurrentTick < (int)m_aParts[m_CurrentPart].size())
				m_aParts[m_CurrentPart].resize(m_CurrentTick);
		}
	}

	char aBuf[64];
	str_format(aBuf, sizeof(aBuf), "Rewound -%d ticks (Now at %d)", Ticks, m_CurrentTick);
	Notify(aBuf);
}

void CArgonTas::Forward(int Ticks)
{
	if(Ticks <= 0)
		return;

	int Total = TotalTicks(m_CurrentPart);
	m_CurrentTick = std::min(Total, m_CurrentTick + Ticks);

	char aBuf[64];
	str_format(aBuf, sizeof(aBuf), "Forwarded +%d ticks (Now at %d)", Ticks, m_CurrentTick);
	Notify(aBuf);
}

void CArgonTas::CleanInputs()
{
	int Part = m_CurrentPart;
	if(Part < 0 || Part >= MAX_TAS_PARTS)
		return;
	auto &vFrames = m_aParts[Part];
	if(vFrames.size() < 2)
	{
		Notify("Not enough frames to clean");
		return;
	}

	int CleanedCount = 0;
	for(size_t i = 1; i + 1 < vFrames.size(); ++i)
	{
		if(vFrames[i - 1].m_Input.m_Direction == vFrames[i + 1].m_Input.m_Direction &&
		   vFrames[i].m_Input.m_Direction != vFrames[i - 1].m_Input.m_Direction &&
		   vFrames[i].m_Input.m_Jump == 0 && vFrames[i].m_Input.m_Hook == 0)
		{
			vFrames[i].m_Input.m_Direction = vFrames[i - 1].m_Input.m_Direction;
			CleanedCount++;
		}
	}
	for(size_t i = 1; i + 1 < vFrames.size(); ++i)
	{
		if(vFrames[i - 1].m_Input.m_WantedWeapon == vFrames[i + 1].m_Input.m_WantedWeapon &&
		   vFrames[i].m_Input.m_WantedWeapon != vFrames[i - 1].m_Input.m_WantedWeapon &&
		   vFrames[i].m_Input.m_Fire == 0)
		{
			vFrames[i].m_Input.m_WantedWeapon = vFrames[i - 1].m_Input.m_WantedWeapon;
			CleanedCount++;
		}
	}
	while(vFrames.size() > 1)
	{
		const auto &Last = vFrames.back().m_Input;
		if(Last.m_Direction == 0 && Last.m_Jump == 0 && Last.m_Hook == 0 && Last.m_Fire == 0)
			vFrames.pop_back();
		else
			break;
	}

	char aBuf[64];
	str_format(aBuf, sizeof(aBuf), "Inputs cleaned: %d redundant spikes removed", CleanedCount);
	Notify(aBuf);
}

void CArgonTas::ApplyFakeAim()
{
	int Part = m_CurrentPart;
	if(Part < 0 || Part >= MAX_TAS_PARTS)
		return;
	auto &vFrames = m_aParts[Part];
	if(vFrames.empty())
	{
		Notify("No frames to apply fake aim");
		return;
	}

	int Mode = g_Config.m_ClArgonTasFakeAimAngles;
	float SpinSpeed = (float)g_Config.m_ClArgonTasFakeAimSpinSpeed;

	for(size_t i = 0; i < vFrames.size(); ++i)
	{
		if(Mode == 1) // Direct / Smooth forward aim
		{
			vec2 Dir = vFrames[i].m_Vel;
			if(length(Dir) < 0.1f)
				Dir = vec2(vFrames[i].m_Input.m_Direction != 0 ? (float)vFrames[i].m_Input.m_Direction : 1.0f, 0.0f);
			else
				Dir = normalize(Dir);
			vFrames[i].m_Input.m_TargetX = (int)(Dir.x * 100.0f);
			vFrames[i].m_Input.m_TargetY = (int)(Dir.y * 100.0f);
		}
		else if(Mode == 2) // Spin
		{
			float Angle = (float)i * (SpinSpeed * 0.05f);
			vFrames[i].m_Input.m_TargetX = (int)(std::cos(Angle) * 100.0f);
			vFrames[i].m_Input.m_TargetY = (int)(std::sin(Angle) * 100.0f);
		}
	}
	Notify("Fake Aim applied to recording");
}

void CArgonTas::ApplyGodMode()
{
	if(!g_Config.m_ClArgonTasGodEnabled)
		return;

	if(g_Config.m_ClArgonTasGodSuper) SendChatCommand("/super");
	if(g_Config.m_ClArgonTasGodInvincible) SendChatCommand("/invincible");
	if(g_Config.m_ClArgonTasGodJetpack) SendChatCommand("/jetpack");
	if(g_Config.m_ClArgonTasGodEndlessHook) SendChatCommand("/endless hook");
	if(g_Config.m_ClArgonTasGodEndlessJump) SendChatCommand("/endless jump");
	if(g_Config.m_ClArgonTasGodSolo) SendChatCommand("/solo");
	if(g_Config.m_ClArgonTasGodNeverFreeze) SendChatCommand("/god");
	if(g_Config.m_ClArgonTasGodDeepFreeze) SendChatCommand("/deep");
	if(g_Config.m_ClArgonTasGodLiveFreeze) SendChatCommand("/livefreeze");
	if(g_Config.m_ClArgonTasGodUnlimitedAmmo) SendChatCommand("/weapons 1");

	if(g_Config.m_ClArgonTasGodJumps > 0)
	{
		char aBuf[32];
		str_format(aBuf, sizeof(aBuf), "/jumps %d", g_Config.m_ClArgonTasGodJumps);
		SendChatCommand(aBuf);
	}
	if(g_Config.m_ClArgonTasGodNoCollision) SendChatCommand("/collision 0");
	if(g_Config.m_ClArgonTasGodNoHookHit) SendChatCommand("/hookhit 0");
	if(g_Config.m_ClArgonTasGodNoHammerHit) SendChatCommand("/hammerhit 0");
	if(g_Config.m_ClArgonTasGodNoGrenadeHit) SendChatCommand("/grenadehit 0");
	if(g_Config.m_ClArgonTasGodNoLaserHit) SendChatCommand("/laserhit 0");
	if(g_Config.m_ClArgonTasGodNoShotgunHit) SendChatCommand("/shotgunhit 0");

	if(g_Config.m_ClArgonTasGodTelegunGun) SendChatCommand("/telegun gun");
	if(g_Config.m_ClArgonTasGodTelegunGrenade) SendChatCommand("/telegun grenade");
	if(g_Config.m_ClArgonTasGodTelegunLaser) SendChatCommand("/telegun laser");

	if(g_Config.m_ClArgonTasGodHammer) SendChatCommand("/weapon hammer");
	if(g_Config.m_ClArgonTasGodGun) SendChatCommand("/weapon gun");
	if(g_Config.m_ClArgonTasGodShotgun) SendChatCommand("/weapon shotgun");
	if(g_Config.m_ClArgonTasGodGrenade) SendChatCommand("/weapon grenade");
	if(g_Config.m_ClArgonTasGodLaser) SendChatCommand("/weapon laser");
	if(g_Config.m_ClArgonTasGodNinja) SendChatCommand("/weapon ninja");

	Notify("God Mode commands executed");
}

int CArgonTas::GetPartTee(int PartIndex, int SlotInPair) const
{
	if(g_Config.m_ClArgonTasPartMode == 0)
		return std::clamp(PartIndex, 0, 3);

	int Group = g_Config.m_ClArgonTasPairGroup;
	int Pair = (PartIndex / 2) % 2;
	int Slot = SlotInPair % 2;

	if(Group == 0)
		return (Pair == 0) ? (Slot == 0 ? 0 : 1) : (Slot == 0 ? 2 : 3);
	else if(Group == 1)
		return (Pair == 0) ? (Slot == 0 ? 0 : 2) : (Slot == 0 ? 1 : 3);
	else
		return (Pair == 0) ? (Slot == 0 ? 0 : 3) : (Slot == 0 ? 1 : 2);
}

void CArgonTas::HandleInput(CNetObj_PlayerInput *pInput, int DummyIndex)
{
	if(!m_pGameClient || !pInput)
		return;

	if(m_State == TAS_STATE_PLAYBACK)
	{
		if(!m_Paused)
		{
			int ReplayPart = (DummyIndex == 0) ? 0 : 1;
			if(g_Config.m_ClArgonTasPartSystem)
				ReplayPart = std::clamp(DummyIndex, 0, MAX_TAS_PARTS - 1);

			if(m_CurrentTick < (int)m_aParts[ReplayPart].size())
			{
				*pInput = m_aParts[ReplayPart][m_CurrentTick].m_Input;
			}

			if(DummyIndex == 0)
			{
				m_CurrentTick++;
				if(m_CurrentTick >= TotalTicks())
				{
					StopPlayback();
					Notify("Playback FINISHED");
				}
			}
		}
		return;
	}

	if(m_State == TAS_STATE_RECORDING)
	{
		if(!m_Paused)
		{
			int ActivePart = m_CurrentPart;
			bool IsActiveController = (DummyIndex == 0);

			if(g_Config.m_ClArgonTasPartSystem && g_Config.m_ClArgonTasPartMode == 1)
			{
				// Pairs: DummyIndex 0 is first in pair, DummyIndex 1 is second
				int Pair = (ActivePart / 2) % 2;
				ActivePart = Pair * 2 + DummyIndex;
				IsActiveController = true;
			}

			if(IsActiveController && ActivePart >= 0 && ActivePart < MAX_TAS_PARTS)
			{
				int LocalCid = (DummyIndex == 0) ? m_pGameClient->m_Snap.m_LocalClientId : m_pGameClient->m_aLocalIds[1];
				vec2 Pos = vec2(0.0f, 0.0f);
				vec2 Vel = vec2(0.0f, 0.0f);
				int Weapon = 0;
				bool InFreeze = false;
				bool Alive = true;

				if(LocalCid >= 0 && LocalCid < MAX_CLIENTS && m_pGameClient->m_Snap.m_aCharacters[LocalCid].m_Active)
				{
					Pos = m_pGameClient->m_aClients[LocalCid].m_RenderPos;
					Vel = m_pGameClient->m_aClients[LocalCid].m_Predicted.m_Vel;
					Weapon = m_pGameClient->m_Snap.m_aCharacters[LocalCid].m_Cur.m_Weapon;
					InFreeze = (m_pArgon != nullptr) ? m_pArgon->GetPlayerFreezeState(LocalCid) : m_pGameClient->m_aClients[LocalCid].m_Predicted.m_IsInFreeze;
					Alive = true;
				}

				STasFrame Frame;
				Frame.m_Input = *pInput;
				Frame.m_Pos = Pos;
				Frame.m_Vel = Vel;
				Frame.m_TargetX = pInput->m_TargetX;
				Frame.m_TargetY = pInput->m_TargetY;
				Frame.m_Weapon = Weapon;
				Frame.m_InFreeze = InFreeze;
				Frame.m_Alive = Alive;

				if(m_CurrentTick < (int)m_aParts[ActivePart].size())
					m_aParts[ActivePart][m_CurrentTick] = Frame;
				else
					m_aParts[ActivePart].push_back(Frame);

				if(DummyIndex == 0)
					m_CurrentTick++;
			}
			else
			{
				// Inactive tees replay previously recorded parts
				int ReplayPart = DummyIndex;
				if(ReplayPart >= 0 && ReplayPart < MAX_TAS_PARTS && m_CurrentTick < (int)m_aParts[ReplayPart].size())
				{
					*pInput = m_aParts[ReplayPart][m_CurrentTick].m_Input;
				}
			}
		}
	}
}

void CArgonTas::OnNewSnapshot()
{
	if(m_State != TAS_STATE_RECORDING || !m_pGameClient)
		return;

	int LocalCid = m_pGameClient->m_Snap.m_LocalClientId;
	if(LocalCid < 0 || LocalCid >= MAX_CLIENTS)
		return;

	bool Active = m_pGameClient->m_Snap.m_aCharacters[LocalCid].m_Active;
	bool InFreeze = Active && ((m_pArgon != nullptr) ? m_pArgon->GetPlayerFreezeState(LocalCid) : m_pGameClient->m_aClients[LocalCid].m_Predicted.m_IsInFreeze);
	vec2 Pos = Active ? m_pGameClient->m_aClients[LocalCid].m_RenderPos : vec2(0.0f, 0.0f);

	// 1. Freeze Trigger
	if(InFreeze && !m_WasInFreeze)
	{
		if(g_Config.m_ClArgonTasAutoRewind && g_Config.m_ClArgonTasAutoRewindFreeze)
		{
			Rewind(g_Config.m_ClArgonTasAutoRewindTicks);
			ResetSection();
		}
		if(g_Config.m_ClArgonTasAutoPause && g_Config.m_ClArgonTasAutoPauseFreeze)
		{
			m_Paused = true;
			Notify("Auto Paused (Hit Freeze)");
		}
	}

	// 2. Death Trigger
	if(!Active && m_WasAlive)
	{
		if(g_Config.m_ClArgonTasAutoRewind && g_Config.m_ClArgonTasAutoRewindDeath)
		{
			Rewind(g_Config.m_ClArgonTasAutoRewindTicks);
		}
		if(g_Config.m_ClArgonTasAutoPause && g_Config.m_ClArgonTasAutoPauseDeath)
		{
			m_Paused = true;
			Notify("Auto Paused (Died)");
		}
	}

	// 3. Teleport Trigger
	if(Active && m_WasAlive && length(Pos - m_LastPos) > 400.0f && length(m_LastPos) > 1.0f)
	{
		if(g_Config.m_ClArgonTasAutoRewind && g_Config.m_ClArgonTasAutoRewindTele)
		{
			Rewind(g_Config.m_ClArgonTasAutoRewindTicks);
		}
		if(g_Config.m_ClArgonTasAutoPause && g_Config.m_ClArgonTasAutoPauseTele)
		{
			m_Paused = true;
			Notify("Auto Paused (Teleported)");
		}
	}

	// 4. Auto Forward Trigger
	if(InFreeze && g_Config.m_ClArgonTasAutoForward)
	{
		Forward(g_Config.m_ClArgonTasAutoForwardTicks);
	}

	m_WasInFreeze = InFreeze;
	m_WasAlive = Active;
	m_LastPos = Pos;
}

void CArgonTas::OnRender()
{
	RenderPath();
	RenderHUD();
}

void CArgonTas::RenderPath()
{
	if(!g_Config.m_ClArgonTasDrawPath || !m_pGameClient)
		return;

	int Part = m_CurrentPart;
	if(Part < 0 || Part >= MAX_TAS_PARTS)
		return;
	const auto &vFrames = m_aParts[Part];
	if(vFrames.size() < 2)
		return;

	int Total = (int)vFrames.size();
	int FramesToShow = g_Config.m_ClArgonTasPathFrames;
	int Start = 0;
	int End = Total - 1;

	if(FramesToShow > 0)
	{
		Start = std::max(0, m_CurrentTick - FramesToShow);
		End = std::min(Total - 1, m_CurrentTick + FramesToShow);
	}

	if(Start >= End)
		return;

	ColorRGBA Col = color_cast<ColorRGBA>(ColorHSLA((float)g_Config.m_ClArgonTasPathColor / 65535.0f, 1.0f, 0.5f, 1.0f));

	std::vector<IGraphics::CLineItem> vLines;
	vLines.reserve(End - Start);
	for(int i = Start; i < End; ++i)
	{
		vLines.emplace_back(vFrames[i].m_Pos, vFrames[i + 1].m_Pos);
	}

	if(!vLines.empty())
	{
		m_pGameClient->Graphics()->TextureClear();
		m_pGameClient->Graphics()->LinesBegin();
		m_pGameClient->Graphics()->SetColor(Col);
		m_pGameClient->Graphics()->LinesDraw(vLines.data(), vLines.size());
		m_pGameClient->Graphics()->LinesEnd();
	}

	if(g_Config.m_ClArgonTasStartTees)
	{
		for(int p = 0; p < MAX_TAS_PARTS; ++p)
		{
			if(m_aParts[p].empty())
				continue;
			vec2 StartPos = m_aParts[p][0].m_Pos;
			std::vector<IGraphics::CLineItem> MarkerLines;
			MarkerLines.emplace_back(StartPos + vec2(-14.0f, 0.0f), StartPos + vec2(14.0f, 0.0f));
			MarkerLines.emplace_back(StartPos + vec2(0.0f, -14.0f), StartPos + vec2(0.0f, 14.0f));
			MarkerLines.emplace_back(StartPos + vec2(-10.0f, -10.0f), StartPos + vec2(10.0f, 10.0f));
			MarkerLines.emplace_back(StartPos + vec2(-10.0f, 10.0f), StartPos + vec2(10.0f, -10.0f));
			m_pGameClient->Graphics()->TextureClear();
			m_pGameClient->Graphics()->LinesBegin();
			m_pGameClient->Graphics()->SetColor(ColorRGBA(0.2f, 1.0f, 0.4f, 0.9f));
			m_pGameClient->Graphics()->LinesDraw(MarkerLines.data(), MarkerLines.size());
			m_pGameClient->Graphics()->LinesEnd();
		}
	}
}

void CArgonTas::RenderHUD()
{
	if(!g_Config.m_ClArgonTasRecordInfo || !m_pGameClient)
		return;

	IGraphics *pGraphics = m_pGameClient->Graphics();
	ITextRender *pTextRender = m_pGameClient->TextRender();

	CScreenRect SavedScreen = pGraphics->GetScreen();
	float ScreenHeight = 300.0f;
	float ScreenWidth = ScreenHeight * pGraphics->ScreenAspect();
	pGraphics->MapScreenToSize(ScreenWidth, ScreenHeight);

	float BoxX = 12.0f;
	float BoxY = 14.0f;
	float BoxW = 148.0f;
	float BoxH = 68.0f;

	CUIRect BoxRect;
	BoxRect.x = BoxX;
	BoxRect.y = BoxY;
	BoxRect.w = BoxW;
	BoxRect.h = BoxH;

	BoxRect.Draw(ColorRGBA(0.04f, 0.07f, 0.12f, 0.85f), IGraphics::CORNER_ALL, 5.0f);

	CUIRect LeftStrip;
	BoxRect.VSplitLeft(3.0f, &LeftStrip, nullptr);
	ColorRGBA AccentCol = ColorRGBA(0.5f, 0.5f, 0.5f, 0.9f);
	const char *pStatusStr = "IDLE";
	if(m_State == TAS_STATE_RECORDING)
	{
		AccentCol = m_Paused ? ColorRGBA(1.0f, 0.8f, 0.2f, 1.0f) : ColorRGBA(1.0f, 0.25f, 0.25f, 1.0f);
		pStatusStr = m_Paused ? "REC (PAUSED)" : "RECORDING";
	}
	else if(m_State == TAS_STATE_PLAYBACK)
	{
		AccentCol = m_Paused ? ColorRGBA(1.0f, 0.8f, 0.2f, 1.0f) : ColorRGBA(0.2f, 0.9f, 0.5f, 1.0f);
		pStatusStr = m_Paused ? "PLAY (PAUSED)" : "PLAYBACK";
	}
	LeftStrip.Draw(AccentCol, IGraphics::CORNER_L, 5.0f);

	float TextX = BoxX + 8.0f;
	float TextY = BoxY + 5.0f;

	float TimeSec = (float)m_CurrentTick / 50.0f;
	int Minutes = (int)TimeSec / 60;
	float Seconds = std::fmod(TimeSec, 60.0f);
	char aTimeBuf[32];
	str_format(aTimeBuf, sizeof(aTimeBuf), "%02d:%05.2f", Minutes, Seconds);

	char aStatusBuf[64];
	str_format(aStatusBuf, sizeof(aStatusBuf), "[TAS] %s  %s", pStatusStr, aTimeBuf);
	pTextRender->TextColor(AccentCol);
	pTextRender->Text(TextX, TextY, 7.5f, aStatusBuf, -1.0f);
	TextY += 12.0f;

	int Total = TotalTicks(m_CurrentPart);
	char aTickBuf[64];
	str_format(aTickBuf, sizeof(aTickBuf), "Tick: %d / %d   TPS: %d", m_CurrentTick, Total, g_Config.m_ClArgonTasTps);
	pTextRender->TextColor(0.85f, 0.88f, 0.92f, 1.0f);
	pTextRender->Text(TextX, TextY, 7.0f, aTickBuf, -1.0f);
	TextY += 11.0f;

	char aPartBuf[64];
	if(g_Config.m_ClArgonTasPartSystem)
	{
		if(g_Config.m_ClArgonTasPartMode == 1)
			str_format(aPartBuf, sizeof(aPartBuf), "Part: Pair %d (Group %d)", (m_CurrentPart / 2) + 1, g_Config.m_ClArgonTasPairGroup + 1);
		else
			str_format(aPartBuf, sizeof(aPartBuf), "Part: Tee %d", m_CurrentPart + 1);
	}
	else
	{
		str_copy(aPartBuf, "Part: Single (Tee 1)");
	}
	pTextRender->TextColor(0.65f, 0.75f, 0.85f, 1.0f);
	pTextRender->Text(TextX, TextY, 7.0f, aPartBuf, -1.0f);
	TextY += 13.0f;

	CNetObj_PlayerInput CurInput = {};
	if(m_State == TAS_STATE_PLAYBACK && m_CurrentTick < (int)m_aParts[0].size())
		CurInput = m_aParts[0][m_CurrentTick].m_Input;
	else
		CurInput = m_pGameClient->m_Controls.m_aInputData[0];

	auto DrawKeyBox = [&](float kx, float ky, float kw, float kh, const char *pTxt, bool Active) {
		CUIRect KR;
		KR.x = kx;
		KR.y = ky;
		KR.w = kw;
		KR.h = kh;
		ColorRGBA BG = Active ? ColorRGBA(0.1f, 0.5f, 0.9f, 0.85f) : ColorRGBA(0.12f, 0.15f, 0.20f, 0.5f);
		KR.Draw(BG, IGraphics::CORNER_ALL, 2.0f);
		pTextRender->TextColor(Active ? ColorRGBA(1.0f, 1.0f, 1.0f, 1.0f) : ColorRGBA(0.5f, 0.55f, 0.6f, 0.7f));
		float Tw = pTextRender->TextWidth(6.5f, pTxt, -1, -1.0f);
		pTextRender->Text(kx + (kw - Tw) * 0.5f, ky + 2.0f, 6.5f, pTxt, -1.0f);
	};

	float Kx = TextX;
	float Ky = TextY;
	DrawKeyBox(Kx, Ky, 14.0f, 11.0f, "A", CurInput.m_Direction < 0);
	Kx += 16.0f;
	DrawKeyBox(Kx, Ky, 14.0f, 11.0f, "D", CurInput.m_Direction > 0);
	Kx += 16.0f;
	DrawKeyBox(Kx, Ky, 24.0f, 11.0f, "JUMP", CurInput.m_Jump != 0);
	Kx += 26.0f;
	DrawKeyBox(Kx, Ky, 24.0f, 11.0f, "HOOK", CurInput.m_Hook != 0);
	Kx += 26.0f;
	DrawKeyBox(Kx, Ky, 24.0f, 11.0f, "FIRE", CurInput.m_Fire != 0);

	pTextRender->TextColor(1.0f, 1.0f, 1.0f, 1.0f);
	pGraphics->MapScreen(SavedScreen);
}

int CArgonTas::RecordScanCallback(const char *pName, int IsDir, int DirType, void *pUser)
{
	(void)DirType;
	if(IsDir)
		return 0;

	const char *pExt = str_endswith(pName, ".tas");
	if(!pExt)
		return 0;

	CArgonTas *pThis = (CArgonTas *)pUser;
	char aBase[64];
	int Len = (int)(pExt - pName);
	str_truncate(aBase, sizeof(aBase), pName, Len);
	pThis->m_vRecordNames.emplace_back(aBase);
	return 0;
}

void CArgonTas::RefreshRecords()
{
	m_vRecordNames.clear();
	if(!m_pGameClient)
		return;

	IStorage *pStorage = m_pGameClient->Storage();
	if(!pStorage)
		return;

	pStorage->CreateFolder("argon", IStorage::TYPE_SAVE);
	pStorage->CreateFolder("argon/tas", IStorage::TYPE_SAVE);
	pStorage->ListDirectory(IStorage::TYPE_ALL, "argon/tas", RecordScanCallback, this);
	std::sort(m_vRecordNames.begin(), m_vRecordNames.end());
}

void CArgonTas::SetSelectedRecordIndex(int Index)
{
	m_SelectedRecordIndex = Index;
	if(Index >= 0 && Index < (int)m_vRecordNames.size())
	{
		str_copy(g_Config.m_ClArgonTasRecordName, m_vRecordNames[Index].c_str());
	}
}

bool CArgonTas::SaveRecord(const char *pName)
{
	if(!m_pGameClient || !pName || !pName[0])
		return false;

	IStorage *pStorage = m_pGameClient->Storage();
	pStorage->CreateFolder("argon", IStorage::TYPE_SAVE);
	pStorage->CreateFolder("argon/tas", IStorage::TYPE_SAVE);

	char aPath[256];
	str_format(aPath, sizeof(aPath), "argon/tas/%s.tas", pName);

	IOHANDLE File = pStorage->OpenFile(aPath, IOFLAG_WRITE, IStorage::TYPE_SAVE);
	if(!File)
	{
		Notify("Error: failed to open file for writing");
		return false;
	}

	char aLine[256];
	str_format(aLine, sizeof(aLine), "ARGONTAS 1\nPARTS %d\n", MAX_TAS_PARTS);
	io_write(File, aLine, str_length(aLine));

	for(int p = 0; p < MAX_TAS_PARTS; ++p)
	{
		str_format(aLine, sizeof(aLine), "PART %d TICKS %d\n", p, (int)m_aParts[p].size());
		io_write(File, aLine, str_length(aLine));

		for(size_t i = 0; i < m_aParts[p].size(); ++i)
		{
			const auto &F = m_aParts[p][i];
			str_format(aLine, sizeof(aLine), "T %d %d %d %d %d %d %d %.2f %.2f\n",
				F.m_Input.m_Direction,
				F.m_Input.m_Jump,
				F.m_Input.m_Fire,
				F.m_Input.m_Hook,
				F.m_Input.m_TargetX,
				F.m_Input.m_TargetY,
				F.m_Input.m_WantedWeapon,
				F.m_Pos.x,
				F.m_Pos.y);
			io_write(File, aLine, str_length(aLine));
		}
	}
	io_close(File);

	RefreshRecords();
	char aBuf[128];
	str_format(aBuf, sizeof(aBuf), "Record saved as '%s'", pName);
	Notify(aBuf);
	return true;
}

bool CArgonTas::LoadRecord(const char *pName)
{
	if(!m_pGameClient || !pName || !pName[0])
		return false;

	IStorage *pStorage = m_pGameClient->Storage();
	char aPath[256];
	str_format(aPath, sizeof(aPath), "argon/tas/%s.tas", pName);

	IOHANDLE File = pStorage->OpenFile(aPath, IOFLAG_READ, IStorage::TYPE_ALL);
	if(!File)
	{
		Notify("Error: record file not found");
		return false;
	}

	CLineReader LineReader;
	if(!LineReader.OpenFile(File))
	{
		Notify("Error: failed to read record file");
		return false;
	}

	for(int p = 0; p < MAX_TAS_PARTS; ++p)
		m_aParts[p].clear();

	int CurPart = 0;
	while(const char *pLine = LineReader.Get())
	{
		if(str_startswith(pLine, "PART "))
		{
			int PartIdx = 0;
			int TicksCount = 0;
			if(sscanf(pLine, "PART %d TICKS %d", &PartIdx, &TicksCount) >= 1)
			{
				CurPart = std::clamp(PartIdx, 0, MAX_TAS_PARTS - 1);
				if(TicksCount > 0)
					m_aParts[CurPart].reserve(TicksCount);
			}
		}
		else if(str_startswith(pLine, "T "))
		{
			int Dir = 0, Jump = 0, Fire = 0, Hook = 0, Tx = 0, Ty = 0, Wep = 0;
			float Px = 0.0f, Py = 0.0f;
			if(sscanf(pLine, "T %d %d %d %d %d %d %d %f %f",
				&Dir, &Jump, &Fire, &Hook, &Tx, &Ty, &Wep, &Px, &Py) >= 7)
			{
				STasFrame Frame = {};
				Frame.m_Input.m_Direction = Dir;
				Frame.m_Input.m_Jump = Jump;
				Frame.m_Input.m_Fire = Fire;
				Frame.m_Input.m_Hook = Hook;
				Frame.m_Input.m_TargetX = Tx;
				Frame.m_Input.m_TargetY = Ty;
				Frame.m_Input.m_WantedWeapon = Wep;
				Frame.m_Pos = vec2(Px, Py);
				m_aParts[CurPart].push_back(Frame);
			}
		}
	}

	m_CurrentTick = 0;
	char aBuf[128];
	str_format(aBuf, sizeof(aBuf), "Record '%s' loaded (%d ticks in Part 1)", pName, (int)m_aParts[0].size());
	Notify(aBuf);
	return true;
}

bool CArgonTas::DeleteRecord(const char *pName)
{
	if(!m_pGameClient || !pName || !pName[0])
		return false;

	IStorage *pStorage = m_pGameClient->Storage();
	char aPath[256];
	str_format(aPath, sizeof(aPath), "argon/tas/%s.tas", pName);

	if(pStorage->RemoveFile(aPath, IStorage::TYPE_SAVE))
	{
		RefreshRecords();
		char aBuf[128];
		str_format(aBuf, sizeof(aBuf), "Record '%s' deleted", pName);
		Notify(aBuf);
		return true;
	}
	return false;
}

// Console Commands Callbacks
void CArgonTas::ConRecord(IConsole::IResult *pResult, void *pUserData)
{
	(void)pResult;
	CArgonTas *pThis = (CArgonTas *)pUserData;
	pThis->ToggleRecord();
}

void CArgonTas::ConPlay(IConsole::IResult *pResult, void *pUserData)
{
	(void)pResult;
	CArgonTas *pThis = (CArgonTas *)pUserData;
	pThis->TogglePlay();
}

void CArgonTas::ConPause(IConsole::IResult *pResult, void *pUserData)
{
	(void)pResult;
	CArgonTas *pThis = (CArgonTas *)pUserData;
	pThis->TogglePause();
}

void CArgonTas::ConClear(IConsole::IResult *pResult, void *pUserData)
{
	(void)pResult;
	CArgonTas *pThis = (CArgonTas *)pUserData;
	pThis->Clear();
}

void CArgonTas::ConReset(IConsole::IResult *pResult, void *pUserData)
{
	(void)pResult;
	CArgonTas *pThis = (CArgonTas *)pUserData;
	pThis->ResetSection();
}

void CArgonTas::ConSwapPart(IConsole::IResult *pResult, void *pUserData)
{
	(void)pResult;
	CArgonTas *pThis = (CArgonTas *)pUserData;
	pThis->SwapPart();
}

void CArgonTas::ConRewind(IConsole::IResult *pResult, void *pUserData)
{
	CArgonTas *pThis = (CArgonTas *)pUserData;
	int Ticks = pResult->NumArguments() > 0 ? pResult->GetInteger(0) : g_Config.m_ClArgonTasRewindTicks;
	pThis->Rewind(Ticks);
}

void CArgonTas::ConForward(IConsole::IResult *pResult, void *pUserData)
{
	CArgonTas *pThis = (CArgonTas *)pUserData;
	int Ticks = pResult->NumArguments() > 0 ? pResult->GetInteger(0) : g_Config.m_ClArgonTasForwardTicks;
	pThis->Forward(Ticks);
}

void CArgonTas::ConCleanInputs(IConsole::IResult *pResult, void *pUserData)
{
	(void)pResult;
	CArgonTas *pThis = (CArgonTas *)pUserData;
	pThis->CleanInputs();
}

void CArgonTas::ConFakeAim(IConsole::IResult *pResult, void *pUserData)
{
	(void)pResult;
	CArgonTas *pThis = (CArgonTas *)pUserData;
	pThis->ApplyFakeAim();
}

void CArgonTas::ConGod(IConsole::IResult *pResult, void *pUserData)
{
	(void)pResult;
	CArgonTas *pThis = (CArgonTas *)pUserData;
	pThis->ApplyGodMode();
}

void CArgonTas::ConSaveRecord(IConsole::IResult *pResult, void *pUserData)
{
	CArgonTas *pThis = (CArgonTas *)pUserData;
	const char *pName = pResult->NumArguments() > 0 ? pResult->GetString(0) : g_Config.m_ClArgonTasRecordName;
	pThis->SaveRecord(pName);
}

void CArgonTas::ConLoadRecord(IConsole::IResult *pResult, void *pUserData)
{
	CArgonTas *pThis = (CArgonTas *)pUserData;
	const char *pName = pResult->NumArguments() > 0 ? pResult->GetString(0) : g_Config.m_ClArgonTasRecordName;
	pThis->LoadRecord(pName);
}

void CArgonTas::ConDeleteRecord(IConsole::IResult *pResult, void *pUserData)
{
	CArgonTas *pThis = (CArgonTas *)pUserData;
	const char *pName = pResult->NumArguments() > 0 ? pResult->GetString(0) : g_Config.m_ClArgonTasRecordName;
	pThis->DeleteRecord(pName);
}

void CArgonTas::ConRefreshRecords(IConsole::IResult *pResult, void *pUserData)
{
	(void)pResult;
	CArgonTas *pThis = (CArgonTas *)pUserData;
	pThis->RefreshRecords();
}

void CArgonTas::OnConsoleInit(IConsole *pConsole)
{
	pConsole->Register("argon_tas_record", "", CFGFLAG_CLIENT, ConRecord, this, "Start or stop TAS recording");
	pConsole->Register("argon_tas_play", "", CFGFLAG_CLIENT, ConPlay, this, "Start or stop TAS playback");
	pConsole->Register("argon_tas_pause", "", CFGFLAG_CLIENT, ConPause, this, "Pause or resume TAS");
	pConsole->Register("argon_tas_clear", "", CFGFLAG_CLIENT, ConClear, this, "Clear TAS recording from memory");
	pConsole->Register("argon_tas_reset", "", CFGFLAG_CLIENT, ConReset, this, "Kill tee and restart section");
	pConsole->Register("argon_tas_swap_part", "", CFGFLAG_CLIENT, ConSwapPart, this, "Swap active part or pair");
	pConsole->Register("argon_tas_rewind", "?i[ticks]", CFGFLAG_CLIENT, ConRewind, this, "Rewind TAS recording");
	pConsole->Register("argon_tas_forward", "?i[ticks]", CFGFLAG_CLIENT, ConForward, this, "Forward TAS recording");
	pConsole->Register("argon_tas_clean_inputs", "", CFGFLAG_CLIENT, ConCleanInputs, this, "Clean redundant inputs");
	pConsole->Register("argon_tas_fake_aim", "", CFGFLAG_CLIENT, ConFakeAim, this, "Apply fake aim angles");
	pConsole->Register("argon_tas_god", "", CFGFLAG_CLIENT, ConGod, this, "Apply TAS god mode cheats");
	pConsole->Register("argon_tas_save", "?r[name]", CFGFLAG_CLIENT, ConSaveRecord, this, "Save TAS record");
	pConsole->Register("argon_tas_load", "?r[name]", CFGFLAG_CLIENT, ConLoadRecord, this, "Load TAS record");
	pConsole->Register("argon_tas_delete", "?r[name]", CFGFLAG_CLIENT, ConDeleteRecord, this, "Delete TAS record");
	pConsole->Register("argon_tas_refresh", "", CFGFLAG_CLIENT, ConRefreshRecords, this, "Refresh TAS records list");
}
