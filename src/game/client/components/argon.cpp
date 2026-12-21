#include "argon.h"

#include "argon_avoid_freeze.h"
#include "argon_hook_avoid.h"

#include <base/fs.h>
#include <base/io.h>
#include <base/math.h>
#include <base/process.h>
#include <base/str.h>
#include <base/time.h>

#include <engine/graphics.h>
#include <engine/shared/config.h>
#include <engine/shared/snapshot.h>
#include <engine/storage.h>

#include <game/client/animstate.h>
#include <game/client/components/chat.h>
#include <game/client/components/tclient/warlist.h>
#include <game/client/gameclient.h>
#include <game/client/prediction/entities/projectile.h>
#include <game/collision.h>
#include <game/mapitems.h>
#include <game/tuning.h>

#include <algorithm>
#include <cmath>


static inline vec2 ClosestPointOnSegment(vec2 SegmentStart, vec2 SegmentEnd, vec2 Point)
{
	vec2 Diff = SegmentEnd - SegmentStart;
	float L2 = dot(Diff, Diff);
	if(L2 < 0.0001f)
		return SegmentStart;
	float d = std::clamp(dot(Point - SegmentStart, Diff) / L2, 0.0f, 1.0f);
	return SegmentStart + Diff * d;
}

#include <engine/console.h>

CArgon::CArgon()
{
	for(int i = 0; i < NUM_DUMMIES; ++i)
	{
		m_aFireCooldown[i] = 0;
		m_aNeedReleaseFire[i] = false;
		m_aSelfUnfreezeFiring[i] = 0;
		m_aSelfUnfreezeAim[i] = vec2(0, 0);
		m_aRestoreWeapon[i] = -1;
		m_aRestoreWeaponTimer[i] = 0;
		m_aRestoreTimeout[i] = 0;
		m_aUnfreezingTeammate[i] = false;
		m_aUnfreezeTargetCid[i] = -1;
		m_aSelfUnfreezing[i] = false;
		m_aRocketSaveKeyHeld[i] = false;
		m_aRocketSaveOneShot[i] = false;
		m_aRocketSaveCooldown[i] = 0;
		m_aRocketSaveNeedRelease[i] = false;
		m_aAutoAledKeyHeld[i] = false;
		m_aAutoAledCooldown[i] = 0;
		m_aAutoAledNeedRelease[i] = false;
		m_aAvoidFreezeKeyHeld[i] = false;
		m_aRespawnTransit[i] = false;
		m_aAvoidWasAlive[i] = false;
		m_aAvoidLastPos[i] = vec2(0.0f, 0.0f);
		m_aAvoidSpawnPos[i] = vec2(0.0f, 0.0f);
		m_aAvoidSpawnTick[i] = 0;
		m_aAimbotKeyHeld[i] = false;
		m_aAutoUnfreezeKeyHeld[i] = false;
		m_aSelfUnfreezeKeyHeld[i] = false;
		m_aAimbotLocked[i] = false;
		m_aAimbotTargetCid[i] = -1;
		m_aAimbotTargetPos[i] = vec2(0, 0);
	}
	m_DummyFireCooldown = 0;
	m_DummyNeedReleaseFire = false;
	m_DummyAssistedMove = false;
	m_DummyRestoreWeapon = -1;
	m_DummyRestoreWeaponTimer = 0;
	m_DummyRestoreTimeout = 0;
	m_DummyRocketSaveKeyHeld = false;
	m_DummyRocketSaveOneShot = false;
	m_DummyRocketSaveCooldown = 0;
	m_DummyRocketSaveNeedRelease = false;
	m_DummyAutoAledNeedRelease = false;
	m_DummyAutoAledCooldown = 0;
	m_DummyAssistKeyHeld = false;
	m_DummyAssistMoveKeyHeld = false;
	m_DummyAssistHookKeyHeld = false;
	m_DummyEvasionKeyHeld = false;
	m_DummyBlockKeyHeld = false;
	m_MainBlockKeyHeld = false;
	for(int d = 0; d < NUM_DUMMIES; ++d)
	{
		m_BlockTargetCid[d] = -1;
		m_BlockAggroTimer[d] = 0;
		m_BlockHookPulseTimer[d] = 0;
		m_vBlockPath[d].clear();
		m_BlockPathTarget[d] = vec2(0, 0);
		m_BlockPathUpdateTimer[d] = 0;
		m_BlockCelebrating[d] = false;
		m_BlockFriendAssistCooldown[d] = 0;
		m_BlockFriendAssistTicks[d] = 0;
		m_BlockHookHoldTimer[d] = 0;
		m_BlockLastHookTarget[d] = -1;
	}
	m_vActiveGrapples.clear();
	m_MainOutOfFreezeTicks = 0;
	m_DummyFrozenTicks = 0;
	m_DummyParkouring = false;
	m_DummyParkourIndex = 0;
	m_DummyParkourStuckTimer = 0;
	m_vMainTrail.clear();
	m_vLearnedBlockManeuvers.clear();
	m_vLearnedDangerZones.clear();
	m_vOpponentProfiles.clear();
	for(int i = 0; i < MAX_CLIENTS; ++i)
	{
		m_aPlayerHistory[i].clear();
		m_aPrevPlayerFrozen[i] = false;
	}
	m_aCurrentMap[0] = '\0';
	m_vNotifications.clear();
	for(int i = 0; i < MAX_CLIENTS; ++i)
		m_aPrevJumped[i] = 0;
	m_PrevSpeed = 0.0f;
	m_SmoothSpeed = 0.0f;
	m_SmoothAccel = 0.0f;
	m_MaxRecordedSpeed = 0.0f;
	m_FreezeVignetteAlpha = 0.0f;
	m_vSoundPulses.clear();
	m_vAirJumpRings.clear();
	m_vLaserShockwaves.clear();
}

void CArgon::OnInit()
{
	m_FrostVignetteTexture = Graphics()->LoadTexture("BestClient/frost_vignette.png", IStorage::TYPE_ALL);
	m_CyberHudTexture = Graphics()->LoadTexture("BestClient/cyber_hud.png", IStorage::TYPE_ALL);
	for(int d = 0; d < NUM_DUMMIES; ++d)
		m_aAiPlanner[d].InitModel();
}

void CArgon::OnReset()
{
	for(int i = 0; i < NUM_DUMMIES; ++i)
	{
		m_aFireCooldown[i] = 0;
		m_aNeedReleaseFire[i] = false;
		m_aSelfUnfreezeFiring[i] = 0;
		m_aSelfUnfreezeAim[i] = vec2(0, 0);
		m_aRestoreWeapon[i] = -1;
		m_aRestoreWeaponTimer[i] = 0;
		m_aRestoreTimeout[i] = 0;
		m_aUnfreezingTeammate[i] = false;
		m_aUnfreezeTargetCid[i] = -1;
		m_aSelfUnfreezing[i] = false;
		m_aRocketSaveKeyHeld[i] = false;
		m_aRocketSaveOneShot[i] = false;
		m_aRocketSaveCooldown[i] = 0;
		m_aRocketSaveNeedRelease[i] = false;
		m_aAutoAledKeyHeld[i] = false;
		m_aAutoAledCooldown[i] = 0;
		m_aAutoAledNeedRelease[i] = false;
		m_aAvoidFreezeKeyHeld[i] = false;
		m_aRespawnTransit[i] = false;
		m_aAvoidWasAlive[i] = false;
		m_aAvoidLastPos[i] = vec2(0.0f, 0.0f);
		m_aAvoidSpawnPos[i] = vec2(0.0f, 0.0f);
		m_aAvoidSpawnTick[i] = 0;
		m_aAimbotKeyHeld[i] = false;
		m_aAutoUnfreezeKeyHeld[i] = false;
		m_aSelfUnfreezeKeyHeld[i] = false;
		m_aAimbotLocked[i] = false;
		m_aAimbotTargetCid[i] = -1;
		m_aAimbotTargetPos[i] = vec2(0, 0);
	}
	m_DummyFireCooldown = 0;
	m_DummyNeedReleaseFire = false;
	m_DummyAssistedMove = false;
	m_DummyRestoreWeapon = -1;
	m_DummyRestoreWeaponTimer = 0;
	m_DummyRestoreTimeout = 0;
	m_DummyRocketSaveKeyHeld = false;
	m_DummyRocketSaveOneShot = false;
	m_DummyRocketSaveCooldown = 0;
	m_DummyRocketSaveNeedRelease = false;
	m_DummyAutoAledNeedRelease = false;
	m_DummyAutoAledCooldown = 0;
	m_DummyAssistKeyHeld = false;
	m_DummyAssistMoveKeyHeld = false;
	m_DummyAssistHookKeyHeld = false;
	m_DummyEvasionKeyHeld = false;
	m_DummyBlockKeyHeld = false;
	m_MainBlockKeyHeld = false;
	for(int d = 0; d < NUM_DUMMIES; ++d)
	{
		m_BlockTargetCid[d] = -1;
		m_BlockAggroTimer[d] = 0;
		m_BlockHookPulseTimer[d] = 0;
		m_vBlockPath[d].clear();
		m_BlockPathTarget[d] = vec2(0, 0);
		m_BlockPathUpdateTimer[d] = 0;
		m_BlockCelebrating[d] = false;
	}
	m_MainOutOfFreezeTicks = 0;
	m_DummyFrozenTicks = 0;
	m_DummyParkouring = false;
	m_DummyParkourIndex = 0;
	m_DummyParkourStuckTimer = 0;
	m_vMainTrail.clear();
	m_Visual.m_Active = false;
	m_Visual.m_Timeout = 0;
	m_Visual.m_vTrajectory.clear();
	m_vNotifications.clear();
	m_vTargetBoxes.clear();
	m_vMovementTrail.clear();
	m_vSoundPulses.clear();
	m_vAirJumpRings.clear();
	m_vLaserShockwaves.clear();
	for(int i = 0; i < MAX_CLIENTS; ++i)
		m_aPrevJumped[i] = 0;
	m_FanValid = false;
	m_FanKey = -1;
	m_PendingAutoVote = false;
	m_AutoVoteTriggerTime = 0;
	m_AutoVoteVal = 0;
	m_LastHookClosestTime = 0;
	for(int d = 0; d < NUM_DUMMIES; ++d)
	{
		m_aAiPlanner[d].Reset();
		mem_zero(&m_aPrevAiInput[d], sizeof(m_aPrevAiInput[d]));
		m_aLastAiTick[d] = -1;
		mem_zero(&m_aLastAiOut[d], sizeof(m_aLastAiOut[d]));
		m_aLastAiActive[d] = false;
		m_aAiFrozenTicks[d] = 0;
		m_aAiLastKillTime[d] = 0;
		m_aAiPendingSlashKill[d] = false;
		m_aAiKillSentTime[d] = 0;
		m_aBridgeFireRevision[d] = 0;
		m_aAiClientId[d] = -1;
		m_aAiSentHistory[d].clear();
		m_aLastBridgeFire[d] = 0;
		m_aBlockAssistCache[d] = SBlockAssistTickCache{};
		m_aBlockAssistCooldown[d] = 0;
		m_aBlockAssistNeedRelease[d] = false;
		m_aBlockAssistRestoreWeapon[d] = -1;
		m_aBlockAssistRestoreTimer[d] = 0;
	}
	m_AssistHasLethal = false;
	m_AssistGuaranteed = false;
	m_vAssistArc.clear();
	m_AssistDangerCid = -1;
	for(auto &State : m_aBridge)
		State = {};
	m_Tas.OnReset();
}

void CArgon::OnMapLoad()
{
	m_AiNodeBridge.Shutdown();
	for(auto &State : m_aBridge)
		State = {};
	if(Client()->State() == IClient::STATE_ONLINE || Client()->State() == IClient::STATE_DEMOPLAYBACK)
	{
		const char *pMap = Client()->ServerInfo().m_aMap;
		if(pMap && str_comp(m_aCurrentMap, pMap) != 0)
		{
			str_copy(m_aCurrentMap, pMap);
		}
	}
	else
	{
		m_aCurrentMap[0] = '\0';
	}
	for(int i = 0; i < MAX_CLIENTS; ++i)
	{
		m_aPlayerHistory[i].clear();
		m_aPrevPlayerFrozen[i] = false;
	}
	for(int d = 0; d < NUM_DUMMIES; ++d)
	{
		m_BlockTargetCid[d] = -1;
		m_BlockAggroTimer[d] = 0;
		m_BlockHookPulseTimer[d] = 0;
		m_vBlockPath[d].clear();
		m_BlockPathTarget[d] = vec2(0, 0);
		m_BlockPathUpdateTimer[d] = 0;
		m_BlockCelebrating[d] = false;
		m_BlockFriendAssistCooldown[d] = 0;
		m_BlockFriendAssistTicks[d] = 0;
		m_aRespawnTransit[d] = false;
		m_aAvoidWasAlive[d] = false;
		m_aAiPlanner[d].OnMapLoad(CollisionIsValid() ? Collision() : nullptr, m_aCurrentMap);
	}
}

void CArgon::OnNewSnapshot()
{
	UpdateBlockLearning();
	m_Tas.OnNewSnapshot();
}

void CArgon::OnServerEvent(int Conn, int Msg, const void *pRawMsg)
{
	if(!m_AiNodeBridge.IsConnected() || Conn < 0 || Conn >= NUM_DUMMIES)
		return;
	auto &State = m_aBridge[Conn];
	if(State.m_Tick < 0)
		return;
	if(Msg == NETMSGTYPE_SV_KILLMSG && State.m_vKills.size() < MAX_CLIENTS)
		State.m_vKills.push_back(*static_cast<const CNetMsg_Sv_KillMsg *>(pRawMsg));
	if(Msg == NETMSGTYPE_SV_PREINPUT && State.m_vPreInputs.size() < MAX_CLIENTS * 24)
		State.m_vPreInputs.push_back(*static_cast<const CNetMsg_Sv_PreInput *>(pRawMsg));
}

void CArgon::OnServerSnapshot(int Conn, int SnapTick, const CSnapshot *pSnap)
{
	if(Conn < 0 || Conn >= NUM_DUMMIES || Client()->State() != IClient::STATE_ONLINE)
		return;
	const int Slot = Conn ^ g_Config.m_ClDummy;
	const bool MainBotOn = g_Config.m_ClArgonBlockBot || m_MainBlockKeyHeld;
	const bool DummyBotOn = Client()->DummyConnected() && (g_Config.m_ClArgonDummyBlocker || g_Config.m_ClArgonBodyguard || m_DummyBlockKeyHeld);
	const bool ThirdBotOn = g_Config.m_ClArgonAiThirdBot != 0;
	for(int i = 0; i < NUM_DUMMIES; ++i)
	{
		// Bind the worker to the physical connection. Swapping the camera
		// with both bots on must not restart either route or forget a target.
		const int Role = i ^ g_Config.m_ClDummy;
		if(Role == 0 ? MainBotOn : DummyBotOn)
			continue;
		if(m_aBridge[i].m_Tick >= 0 && m_AiNodeBridge.IsConnected())
		{
			SBridgeBotCfg Off;
			Off.m_Slot = i;
			m_AiNodeBridge.SendConfig(Off);
		}
		if(m_aBridge[i].m_Tick >= 0)
			m_aBridge[i] = {};
		m_aAiClientId[Role] = -1;
		m_aLastAiActive[Role] = false;
		m_aBridgeFireRevision[i] = 0;
	}
	if(!ThirdBotOn && m_AiNodeBridge.IsConnected())
	{
		SBridgeBotCfg Off;
		Off.m_Slot = 2;
		m_AiNodeBridge.SendConfig(Off);
	}
	const bool LocalSlotOn = (Slot == 0 ? MainBotOn : DummyBotOn);
	if(!LocalSlotOn && !ThirdBotOn)
		return;

	if(!m_AiNodeBridge.EnsureStarted())
		return;
	m_AiNodeBridge.Poll();
	if(!m_AiNodeBridge.IsConnected())
		return;

	std::string Reply;
	while(m_AiNodeBridge.ConsumeReply(Reply))
		GameClient()->m_Chat.Echo(Reply.c_str());

	if(ThirdBotOn && Conn == g_Config.m_ClDummy)
	{
		char aThirdHost[128] = "127.0.0.1";
		int ThirdPort = 8303;
		const char *pAddr3 = Client()->ConnectAddressString();
		if(pAddr3 && pAddr3[0])
		{
			str_copy(aThirdHost, pAddr3, sizeof(aThirdHost));
			char *pColon3 = std::strrchr(aThirdHost, ':');
			if(pColon3 && pColon3[1])
			{
				*pColon3 = '\0';
				ThirdPort = std::max(1, str_toint(pColon3 + 1));
			}
		}
		const int ThirdMode = std::clamp(g_Config.m_ClArgonAiThirdMode, 0, 4);
		const char *pThirdWb = ThirdMode == 2 ? "left" : ThirdMode == 3 ? "right" :
						       ThirdMode == 4          ? "auto" :
										 "off";
		std::vector<std::string> vFriendNames;
		std::vector<std::string> vWarNames;
		auto AddUniqueName = [](std::vector<std::string> &vList, const char *pName) {
			if(!pName || !pName[0])
				return;
			for(const std::string &Existing : vList)
			{
				if(str_comp_nocase(Existing.c_str(), pName) == 0)
					return;
			}
			vList.emplace_back(pName);
		};
		const int MainLocalId = GameClient()->m_aLocalIds[0];
		const int DummyLocalId = Client()->DummyConnected() ? GameClient()->m_aLocalIds[1] : -1;
		const int MainTeam = (MainLocalId >= 0 && MainLocalId < MAX_CLIENTS) ? GameClient()->m_Teams.Team(MainLocalId) : 0;
		if(MainLocalId >= 0 && MainLocalId < MAX_CLIENTS)
			AddUniqueName(vFriendNames, GameClient()->m_aClients[MainLocalId].m_aName);
		if(DummyLocalId >= 0 && DummyLocalId < MAX_CLIENTS)
			AddUniqueName(vFriendNames, GameClient()->m_aClients[DummyLocalId].m_aName);
		for(int i = 0; i < MAX_CLIENTS; i++)
		{
			if(!GameClient()->m_aClients[i].m_Active || !GameClient()->m_aClients[i].m_aName[0] || IsThirdBotClient(i))
				continue;
			const bool SameNonZeroTeam = MainTeam > 0 && GameClient()->m_Teams.Team(i) == MainTeam;
			const bool Friendly = IsTeamPlayer(i) || SameNonZeroTeam ||
					      (g_Config.m_ClArgonAimbotIgnoreFriends && GameClient()->m_aClients[i].m_Friend);
			if(Friendly)
				AddUniqueName(vFriendNames, GameClient()->m_aClients[i].m_aName);
			else if(MainLocalId >= 0 && IsWarPlayer(i))
				AddUniqueName(vWarNames, GameClient()->m_aClients[i].m_aName);
		}
		std::sort(vFriendNames.begin(), vFriendNames.end());
		std::sort(vWarNames.begin(), vWarNames.end());
		auto JoinLines = [](const std::vector<std::string> &vList) {
			std::string Out;
			for(const std::string &Item : vList)
			{
				if(!Out.empty())
					Out.push_back('\n');
				Out += Item;
			}
			return Out;
		};
		const std::string FriendsStr = JoinLines(vFriendNames);
		const std::string WarsStr = JoinLines(vWarNames);
		const int PrimaryMateId = (MainLocalId >= 0 && MainLocalId < MAX_CLIENTS) ? MainLocalId : DummyLocalId;
		const int SecondaryMateId = (MainLocalId >= 0 && MainLocalId < MAX_CLIENTS && DummyLocalId >= 0 && DummyLocalId < MAX_CLIENTS && DummyLocalId != MainLocalId) ? DummyLocalId : -1;
		SBridgeBotCfg Cfg3;
		Cfg3.m_Slot = 2;
		Cfg3.m_Active = true;
		Cfg3.m_OwnId = -1;
		Cfg3.m_Strong = g_Config.m_ClArgonAiStrong != 0;
		Cfg3.m_Experimental = g_Config.m_ClArgonAiExperimental != 0;
		Cfg3.m_FinishBlock = g_Config.m_ClArgonAiFinishBlock != 0;
		Cfg3.m_pWbMode = pThirdWb;
		Cfg3.m_PartnerId = PrimaryMateId;
		Cfg3.m_pPartnerName = (PrimaryMateId >= 0 && PrimaryMateId < MAX_CLIENTS) ? GameClient()->m_aClients[PrimaryMateId].m_aName : "";
		Cfg3.m_pPartnerClan = (PrimaryMateId >= 0 && PrimaryMateId < MAX_CLIENTS) ? GameClient()->m_aClients[PrimaryMateId].m_aClan : "";
		Cfg3.m_SecondPartnerId = SecondaryMateId;
		Cfg3.m_pSecondPartnerName = (SecondaryMateId >= 0 && SecondaryMateId < MAX_CLIENTS) ? GameClient()->m_aClients[SecondaryMateId].m_aName : "";
		Cfg3.m_pExtraFriends = FriendsStr.c_str();
		Cfg3.m_pExtraWars = WarsStr.c_str();
		Cfg3.m_pName = g_Config.m_ClArgonAiThirdName[0] ? g_Config.m_ClArgonAiThirdName : "ArgonBot3";
		Cfg3.m_pClan = g_Config.m_ClArgonAiThirdClan;
		Cfg3.m_pSkin = g_Config.m_ClArgonAiThirdSkin[0] ? g_Config.m_ClArgonAiThirdSkin : "default";
		Cfg3.m_pHost = aThirdHost;
		Cfg3.m_Port = ThirdPort;
		m_AiNodeBridge.SendConfig(Cfg3);
	}
	if(!LocalSlotOn)
		return;

	// Send the actual loaded map before creating either controller.
	if(!GameClient()->Map() || !GameClient()->Map()->IsLoaded())
		return;
	const char *pMapName = Client()->ServerInfo().m_aMap[0] ? Client()->ServerInfo().m_aMap : GameClient()->Map()->BaseName();
	if(!m_AiNodeBridge.HasSentMap(pMapName))
	{
		const char *pRelPath = GameClient()->Map()->Path();
		if(pMapName && pMapName[0] && pRelPath && pRelPath[0])
		{
			char aOpenedPath[IO_MAX_PATH_LENGTH] = {};
			IOHANDLE MapHandle = Storage()->OpenFile(pRelPath, IOFLAG_READ, IStorage::TYPE_ALL, aOpenedPath, sizeof(aOpenedPath));
			if(MapHandle)
			{
				io_close(MapHandle);
				char aAbsPath[IO_MAX_PATH_LENGTH] = {};
				if(aOpenedPath[0] && !fs_is_relative_path(aOpenedPath))
				{
					m_AiNodeBridge.SendMap(pMapName, aOpenedPath);
				}
				else if(aOpenedPath[0] && fs_is_relative_path(aOpenedPath))
				{
					if(fs_getcwd(aAbsPath, sizeof(aAbsPath)))
					{
						str_append(aAbsPath, "/");
						str_append(aAbsPath, aOpenedPath);
						if(fs_is_file(aAbsPath))
							m_AiNodeBridge.SendMap(pMapName, aAbsPath);
					}
				}
				if(!m_AiNodeBridge.HasSentMap(pMapName))
				{
					void *pMapData = nullptr;
					unsigned MapLen = 0;
					if(Storage()->ReadFile(pRelPath, IStorage::TYPE_ALL, &pMapData, &MapLen) && pMapData && MapLen > 0)
					{
						m_AiNodeBridge.SendMap(pMapName, nullptr, pMapData, (int)MapLen);
						free(pMapData);
					}
				}
			}
		}
	}

	if(!m_AiNodeBridge.HasSentMap(pMapName))
		return;

	auto AppendEsc = [](std::string &Dst, const char *pStr) {
		Dst.push_back('"');
		if(pStr)
		{
			for(const unsigned char *p = (const unsigned char *)pStr; *p != 0; p++)
			{
				unsigned char c = *p;
				if(c == '"' || c == '\\')
				{
					Dst.push_back('\\');
					Dst.push_back((char)c);
				}
				else if(c >= 0x20)
				{
					Dst.push_back((char)c);
				}
			}
		}
		Dst.push_back('"');
	};

	// A spectator's view can omit both the dummy and its nearby targets.
	// Use this connection's own IDs, characters, player latency and weapons.
	const CNetObj_PlayerInfo *apPlayers[MAX_CLIENTS] = {};
	const CNetObj_ClientInfo *apClients[MAX_CLIENTS] = {};
	int OwnId = -1;
	for(int i = 0; i < pSnap->NumItems(); ++i)
	{
		const auto *pItem = pSnap->GetItem(i);
		const int Id = pItem->Id();
		if(Id < 0 || Id >= MAX_CLIENTS)
			continue;
		const int Type = pSnap->GetItemType(i);
		if(Type == NETOBJTYPE_PLAYERINFO && pSnap->GetItemSize(i) >= (int)sizeof(CNetObj_PlayerInfo))
		{
			apPlayers[Id] = reinterpret_cast<const CNetObj_PlayerInfo *>(pItem->Data());
			if(apPlayers[Id]->m_Local)
				OwnId = Id;
		}
		else if(Type == NETOBJTYPE_CLIENTINFO && pSnap->GetItemSize(i) >= (int)sizeof(CNetObj_ClientInfo))
			apClients[Id] = reinterpret_cast<const CNetObj_ClientInfo *>(pItem->Data());
	}
	if(OwnId < 0 || OwnId != GameClient()->m_aLocalIds[Conn])
		return;
	auto &State = m_aBridge[Conn];
	if(State.m_OwnId != OwnId || SnapTick < State.m_Tick)
		State = {};
	if(SnapTick == State.m_Tick)
		return;
	State.m_Tick = SnapTick;
	State.m_OwnId = OwnId;
	const int PartnerId = Client()->DummyConnected() ? GameClient()->m_aLocalIds[!Conn] : -1;
	const int AiMode = std::clamp(g_Config.m_ClArgonAiMode, 0, 4);
	const char *pWbStr = AiMode == 2 ? "left" : AiMode == 3 ? "right" :
					    AiMode == 4         ? "auto" :
								  "off";

	char aHost[128] = "127.0.0.1";
	int ServerPort = 8303;
	const char *pAddr = Client()->ConnectAddressString();
	if(pAddr && pAddr[0])
	{
		str_copy(aHost, pAddr, sizeof(aHost));
		char *pColon = std::strrchr(aHost, ':');
		if(pColon && pColon[1])
		{
			*pColon = '\0';
			ServerPort = std::max(1, str_toint(pColon + 1));
		}
	}

	SBridgeBotCfg Cfg;
	Cfg.m_Slot = Conn;
	Cfg.m_Active = true;
	Cfg.m_OwnId = OwnId;
	Cfg.m_Strong = g_Config.m_ClArgonAiStrong != 0;
	Cfg.m_Experimental = g_Config.m_ClArgonAiExperimental != 0;
	Cfg.m_FinishBlock = g_Config.m_ClArgonAiFinishBlock != 0;
	Cfg.m_pWbMode = pWbStr;
	if(PartnerId >= 0 && PartnerId < MAX_CLIENTS)
	{
		Cfg.m_PartnerId = PartnerId;
		Cfg.m_pPartnerName = GameClient()->m_aClients[PartnerId].m_aName;
		Cfg.m_pPartnerClan = GameClient()->m_aClients[PartnerId].m_aClan;
	}
	Cfg.m_pName = GameClient()->m_aClients[OwnId].m_aName;
	Cfg.m_pClan = GameClient()->m_aClients[OwnId].m_aClan;
	Cfg.m_pSkin = GameClient()->m_aClients[OwnId].m_aSkinName;
	Cfg.m_pHost = aHost;
	Cfg.m_Port = ServerPort;
	m_AiNodeBridge.SendConfig(Cfg);

	std::string ClientsJson = "[";
	std::string PlayersJson = "[";
	std::string DdPlayersJson = "[";
	bool FirstC = true, FirstP = true, FirstDp = true;

	std::string TeamsJson = "[";
	const int OurTeam = GameClient()->m_Teams.Team(OwnId);
	for(int i = 0; i < MAX_CLIENTS; ++i)
	{
		int Tm = GameClient()->m_Teams.Team(i);
		if(i > 0)
			TeamsJson.push_back(',');
		TeamsJson += std::to_string(Tm);
		if(!apPlayers[i] && !apClients[i])
			continue;
		char aName[MAX_NAME_LENGTH] = {};
		char aClan[MAX_CLAN_LENGTH] = {};
		if(const auto *pInfo = apClients[i])
		{
			IntsToStr(pInfo->m_aName, std::size(pInfo->m_aName), aName, sizeof(aName));
			IntsToStr(pInfo->m_aClan, std::size(pInfo->m_aClan), aClan, sizeof(aClan));
		}
		else
		{
			str_copy(aName, GameClient()->m_aClients[i].m_aName);
			str_copy(aClan, GameClient()->m_aClients[i].m_aClan);
		}

		if(!FirstC)
			ClientsJson.push_back(',');
		FirstC = false;
		ClientsJson += "{\"id\":" + std::to_string(i) + ",\"name\":";
		AppendEsc(ClientsJson, aName);
		ClientsJson += ",\"clan\":";
		AppendEsc(ClientsJson, aClan);
		// Transient client relations must never be written into the standalone bot's lists.
		const bool IsThirdBot = IsThirdBotClient(i, aName);
		const bool Friendly = IsTeamPlayer(i) || IsThirdBot || (OurTeam > 0 && Tm == OurTeam) ||
				      (g_Config.m_ClArgonAimbotIgnoreFriends && GameClient()->m_aClients[i].m_Friend);
		if(Friendly)
			ClientsJson += ",\"relation\":\"friend\"";
		else if(GameClient()->m_aLocalIds[0] >= 0 && IsWarPlayer(i))
			ClientsJson += ",\"relation\":\"war\"";
		ClientsJson.push_back('}');

		const CNetObj_PlayerInfo *pPi = apPlayers[i];
		if(pPi)
		{
			if(!FirstP)
				PlayersJson.push_back(',');
			FirstP = false;
			PlayersJson += "{\"local\":" + std::to_string(pPi->m_Local) +
				       ",\"client_id\":" + std::to_string(pPi->m_ClientId) +
				       ",\"team\":" + std::to_string(pPi->m_Team) +
				       ",\"score\":" + std::to_string(pPi->m_Score) +
				       ",\"latency\":" + std::to_string(pPi->m_Latency) + "}";
		}
	}
	ClientsJson.push_back(']');
	PlayersJson.push_back(']');
	std::string SwitchesJson = "[";
	std::string PickupsJson = "[";
	std::string KillsJson = "[";
	for(const auto &Kill : State.m_vKills)
	{
		if(KillsJson.size() > 1)
			KillsJson.push_back(',');
		KillsJson += "{\"killer_id\":" + std::to_string(Kill.m_Killer) +
			     ",\"victim_id\":" + std::to_string(Kill.m_Victim) + ",\"weapon\":" + std::to_string(Kill.m_Weapon) + "}";
	}
	State.m_vKills.clear();
	KillsJson.push_back(']');
	TeamsJson.push_back(']');

	std::string CharsJson = "[";
	std::string DdCharsJson = "[";
	std::string ProjsJson = "[";
	std::string LasersJson = "[";
	std::string ExProjsJson = "[";
	std::string ExLasersJson = "[";
	std::string HitsJson = "[";
	bool FirstCh = true, FirstDc = true, FirstPr = true, FirstLa = true, FirstEp = true, FirstEl = true, FirstHit = true;
	int GameInfoFlags2 = 0;
	bool HasGameInfoEx = false;

	const int NumItems = pSnap->NumItems();
	for(int idx = 0; idx < NumItems; idx++)
	{
		IClient::CSnapItem Item;
		Item.m_Id = pSnap->GetItem(idx)->Id();
		Item.m_Type = pSnap->GetItemType(idx);
		Item.m_pData = pSnap->GetItem(idx)->Data();
		Item.m_DataSize = pSnap->GetItemSize(idx);
		if(!Item.m_pData)
			continue;
		if(Item.m_Type == NETOBJTYPE_CHARACTER && Item.m_DataSize >= (int)sizeof(CNetObj_Character))
		{
			const auto *pC = static_cast<const CNetObj_Character *>(Item.m_pData);
			if(!FirstCh)
				CharsJson.push_back(',');
			FirstCh = false;
			char aBuf[512];
			std::snprintf(
				aBuf,
				sizeof(aBuf),
				"{\"client_id\":%d,\"player_flags\":%d,\"health\":%d,\"armor\":%d,\"ammo_count\":%d,\"weapon\":%d,\"emote\":%d,\"attack_tick\":%d,"
				"\"character_core\":{\"tick\":%d,\"x\":%d,\"y\":%d,\"vel_x\":%d,\"vel_y\":%d,\"angle\":%d,\"direction\":%d,\"jumped\":%d,"
				"\"hooked_player\":%d,\"hook_state\":%d,\"hook_tick\":%d,\"hook_x\":%d,\"hook_y\":%d,\"hook_dx\":%d,\"hook_dy\":%d}}",
				Item.m_Id, pC->m_PlayerFlags, pC->m_Health, pC->m_Armor, pC->m_AmmoCount, pC->m_Weapon, pC->m_Emote, pC->m_AttackTick,
				pC->m_Tick, pC->m_X, pC->m_Y, pC->m_VelX, pC->m_VelY, pC->m_Angle, pC->m_Direction, pC->m_Jumped,
				pC->m_HookedPlayer, pC->m_HookState, pC->m_HookTick, pC->m_HookX, pC->m_HookY, pC->m_HookDx, pC->m_HookDy);
			CharsJson.append(aBuf);
		}
		else if(Item.m_Type == NETOBJTYPE_DDNETCHARACTER && Item.m_DataSize >= (int)sizeof(CNetObj_DDNetCharacter))
		{
			const auto *pDc = static_cast<const CNetObj_DDNetCharacter *>(Item.m_pData);
			if(!FirstDc)
				DdCharsJson.push_back(',');
			FirstDc = false;
			char aBuf[512];
			std::snprintf(
				aBuf,
				sizeof(aBuf),
				"{\"id\":%d,\"m_Flags\":%d,\"m_FreezeEnd\":%d,\"m_Jumps\":%d,\"m_JumpedTotal\":%d,\"m_FreezeStart\":%d,\"m_StrongWeakID\":%d,\"m_TeleCheckpoint\":%d,\"m_NinjaActivationTick\":%d}",
				Item.m_Id, pDc->m_Flags, pDc->m_FreezeEnd, pDc->m_Jumps, pDc->m_JumpedTotal, pDc->m_FreezeStart, pDc->m_StrongWeakId, pDc->m_TeleCheckpoint, pDc->m_NinjaActivationTick);
			DdCharsJson.append(aBuf);
		}
		else if(Item.m_Type == NETOBJTYPE_PROJECTILE && Item.m_DataSize >= (int)sizeof(CNetObj_Projectile))
		{
			const auto *pPr = static_cast<const CNetObj_Projectile *>(Item.m_pData);
			if(!FirstPr)
				ProjsJson.push_back(',');
			FirstPr = false;
			char aBuf[192];
			std::snprintf(aBuf, sizeof(aBuf), "{\"x\":%d,\"y\":%d,\"vel_x\":%d,\"vel_y\":%d,\"type_\":%d,\"start_tick\":%d}", pPr->m_X, pPr->m_Y, pPr->m_VelX, pPr->m_VelY, pPr->m_Type, pPr->m_StartTick);
			ProjsJson.append(aBuf);
		}
		else if(Item.m_Type == NETOBJTYPE_LASER && Item.m_DataSize >= (int)sizeof(CNetObj_Laser))
		{
			const auto *pLa = static_cast<const CNetObj_Laser *>(Item.m_pData);
			if(!FirstLa)
				LasersJson.push_back(',');
			FirstLa = false;
			char aBuf[160];
			std::snprintf(aBuf, sizeof(aBuf), "{\"x\":%d,\"y\":%d,\"from_x\":%d,\"from_y\":%d,\"start_tick\":%d}", pLa->m_X, pLa->m_Y, pLa->m_FromX, pLa->m_FromY, pLa->m_StartTick);
			LasersJson.append(aBuf);
		}
		else if(Item.m_Type == NETOBJTYPE_DDNETPROJECTILE && Item.m_DataSize >= 40)
		{
			const int *pInts = static_cast<const int *>(Item.m_pData);
			const int N = std::min(12, Item.m_DataSize / 4);
			if(!FirstEp)
				ExProjsJson.push_back(',');
			FirstEp = false;
			ExProjsJson += "{\"id\":" + std::to_string(Item.m_Id) + ",\"data\":[";
			for(int k = 0; k < N; k++)
			{
				if(k > 0)
					ExProjsJson.push_back(',');
				ExProjsJson += std::to_string(pInts[k]);
			}
			ExProjsJson += "]}";
		}
		else if(Item.m_Type == NETOBJTYPE_DDNETLASER && Item.m_DataSize >= 24)
		{
			const int *pInts = static_cast<const int *>(Item.m_pData);
			const int N = std::min(10, Item.m_DataSize / 4);
			if(!FirstEl)
				ExLasersJson.push_back(',');
			FirstEl = false;
			ExLasersJson += "{\"id\":" + std::to_string(Item.m_Id) + ",\"data\":[";
			for(int k = 0; k < N; k++)
			{
				if(k > 0)
					ExLasersJson.push_back(',');
				ExLasersJson += std::to_string(pInts[k]);
			}
			ExLasersJson += "]}";
		}
		else if(Item.m_Type == NETOBJTYPE_DDNETPLAYER && Item.m_DataSize >= (int)sizeof(CNetObj_DDNetPlayer))
		{
			const auto *pPlayer = static_cast<const CNetObj_DDNetPlayer *>(Item.m_pData);
			if(!FirstDp)
				DdPlayersJson.push_back(',');
			FirstDp = false;
			DdPlayersJson += "{\"id\":" + std::to_string(Item.m_Id) +
					 ",\"flags\":" + std::to_string(pPlayer->m_Flags) +
					 ",\"finishSec\":" + std::to_string(pPlayer->m_FinishTimeSeconds) +
					 ",\"finishMs\":" + std::to_string(pPlayer->m_FinishTimeMillis) + "}";
		}
		else if(Item.m_Type == NETOBJTYPE_SWITCHSTATE || Item.m_Type == NETOBJTYPE_DDNETPICKUP)
		{
			const bool SwitchState = Item.m_Type == NETOBJTYPE_SWITCHSTATE;
			std::string &Json = SwitchState ? SwitchesJson : PickupsJson;
			if(Json.size() > 1)
				Json.push_back(',');
			Json += (SwitchState ? "{\"team\":" : "{\"id\":") + std::to_string(Item.m_Id) + ",\"data\":[";
			const int *pInts = static_cast<const int *>(Item.m_pData);
			for(int k = 0; k < Item.m_DataSize / (int)sizeof(int); ++k)
			{
				if(k)
					Json.push_back(',');
				Json += std::to_string(pInts[k]);
			}
			Json += "]}";
		}
		else if(Item.m_Type == NETOBJTYPE_GAMEINFOEX && Item.m_DataSize >= 3 * (int)sizeof(int))
		{
			const auto *pGi = static_cast<const CNetObj_GameInfoEx *>(Item.m_pData);
			GameInfoFlags2 = pGi->m_Flags2;
			HasGameInfoEx = true;
		}
		else if(Item.m_Type == NETEVENTTYPE_HAMMERHIT && Item.m_DataSize >= (int)sizeof(CNetEvent_HammerHit))
		{
			const auto *pEv = static_cast<const CNetEvent_HammerHit *>(Item.m_pData);
			if(!FirstHit)
				HitsJson.push_back(',');
			FirstHit = false;
			HitsJson += "{\"x\":" + std::to_string(pEv->m_X) + ",\"y\":" + std::to_string(pEv->m_Y) + "}";
		}
	}
	DdPlayersJson.push_back(']');
	SwitchesJson.push_back(']');
	PickupsJson.push_back(']');
	CharsJson.push_back(']');
	DdCharsJson.push_back(']');
	ProjsJson.push_back(']');
	LasersJson.push_back(']');
	ExProjsJson.push_back(']');
	ExLasersJson.push_back(']');
	HitsJson.push_back(']');

	std::string PreInJson = "[";
	for(const auto &Pi : State.m_vPreInputs)
	{
		if(PreInJson.size() > 1)
			PreInJson.push_back(',');
		char aBuf[384];
		std::snprintf(aBuf, sizeof(aBuf),
			"{\"owner\":%d,\"tick\":%d,\"direction\":%d,\"targetX\":%d,\"targetY\":%d,\"jump\":%d,\"fire\":%d,\"hook\":%d,\"wantedWeapon\":%d,\"nextWeapon\":%d,\"prevWeapon\":%d}",
			Pi.m_Owner, Pi.m_IntendedTick, Pi.m_Direction, Pi.m_TargetX, Pi.m_TargetY, Pi.m_Jump, Pi.m_Fire, Pi.m_Hook, Pi.m_WantedWeapon, Pi.m_NextWeapon, Pi.m_PrevWeapon);
		PreInJson.append(aBuf);
	}
	State.m_vPreInputs.clear();
	PreInJson.push_back(']');

	// Report what actually went out, including the tick a held input changed.
	// A snapshot can arrive several ticks before the displayed game state.
	const int Lead = std::clamp(Client()->PredGameTick(g_Config.m_ClDummy) - SnapTick, 0, 12);
	std::string Sent = "[";
	while(State.m_Applied.size() > 1 && State.m_Applied[1].m_Tick <= SnapTick)
		State.m_Applied.pop_front();
	for(const auto &Old : State.m_Applied)
	{
		const auto &In = Old.m_Input;
		if(Sent.size() > 1)
			Sent.push_back(',');
		char aBuf[256];
		std::snprintf(aBuf, sizeof(aBuf), "[%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d]",
			Old.m_Tick, In.m_Direction, In.m_TargetX, In.m_TargetY, In.m_Jump, In.m_Fire, In.m_Hook,
			In.m_PlayerFlags, In.m_WantedWeapon, In.m_NextWeapon, In.m_PrevWeapon);
		Sent.append(aBuf);
	}
	Sent.push_back(']');

	std::string TuneJson = "[";
	const CTuningParams &Tune = GameClient()->m_aTuning[Conn];
	for(int i = 0; i < CTuningParams::Num(); ++i)
	{
		if(i)
			TuneJson.push_back(',');
		TuneJson += std::to_string(Tune.NetworkArray()[i]);
	}
	TuneJson.push_back(']');
	std::string Msg = "{\"type\":\"snap\",\"slot\":" + std::to_string(Conn) +
			  ",\"tick\":" + std::to_string(SnapTick) +
			  ",\"ownId\":" + std::to_string(OwnId) +
			  (HasGameInfoEx ? (",\"gameInfoFlags2\":" + std::to_string(GameInfoFlags2)) : std::string()) +
			  ",\"lead\":" + std::to_string(Lead + State.m_ExtraTicks) +
			  ",\"sent\":" + Sent +
			  ",\"teams\":" + TeamsJson +
			  ",\"tuneParams\":" + TuneJson +
			  ",\"switches\":" + SwitchesJson +
			  ",\"pickups\":" + PickupsJson +
			  ",\"kills\":" + KillsJson +
			  (!FirstHit ? (",\"hammerHits\":" + HitsJson) : std::string()) +
			  (PreInJson.size() > 2 ? (",\"preInputs\":" + PreInJson) : std::string()) +
			  ",\"clients\":" + ClientsJson +
			  ",\"players\":" + PlayersJson +
			  (!FirstDp ? (",\"ddnetPlayers\":" + DdPlayersJson) : std::string()) +
			  ",\"chars\":" + CharsJson +
			  ",\"ddnetChars\":" + DdCharsJson +
			  (!FirstPr ? (",\"projs\":" + ProjsJson) : std::string()) +
			  (!FirstLa ? (",\"lasers\":" + LasersJson) : std::string()) +
			  (!FirstEp ? (",\"exProjs\":" + ExProjsJson) : std::string()) +
			  (!FirstEl ? (",\"exLasers\":" + ExLasersJson) : std::string()) +
			  "}\n";
	m_AiNodeBridge.SendLine(Msg);
}

void CArgon::Notify(const char *pMsg, ColorRGBA Color, const char *pTitle)
{
	(void)Color;
	if(g_Config.m_ClArgonAimbotNotifications)
	{
		char aBuf[512];
		str_format(aBuf, sizeof(aBuf), "[%s] %s", pTitle ? pTitle : "Argon", pMsg);
		GameClient()->m_Chat.Echo(aBuf);
	}
}

void CArgon::ConKeyRocketSave(IConsole::IResult *pResult, void *pUserData)
{
	if(pResult->GetInteger(0))
	{
		ConToggleRocketSave(pResult, pUserData);
	}
}

void CArgon::ConRocketSave(IConsole::IResult *pResult, void *pUserData)
{
	CArgon *pThis = (CArgon *)pUserData;
	pThis->m_aRocketSaveOneShot[g_Config.m_ClDummy] = true;
	pThis->Notify("Rocket Save: FIRED", ColorRGBA(1.0f, 0.6f, 0.2f, 1.0f));
}

void CArgon::ConToggleRocketSave(IConsole::IResult *pResult, void *pUserData)
{
	CArgon *pThis = (CArgon *)pUserData;
	g_Config.m_ClArgonRocketSave ^= 1;
	pThis->Notify(g_Config.m_ClArgonRocketSave ? "Auto Rocket Save: ON" : "Auto Rocket Save: OFF",
		g_Config.m_ClArgonRocketSave ? ColorRGBA(1.0f, 0.6f, 0.2f, 1.0f) : ColorRGBA(0.9f, 0.3f, 0.3f, 1.0f));
}

void CArgon::ConKeyDummyRocketSave(IConsole::IResult *pResult, void *pUserData)
{
	if(pResult->GetInteger(0))
	{
		ConToggleDummyRocketSave(pResult, pUserData);
	}
}

void CArgon::ConDummyRocketSave(IConsole::IResult *pResult, void *pUserData)
{
	CArgon *pThis = (CArgon *)pUserData;
	pThis->m_DummyRocketSaveOneShot = true;
	pThis->Notify("Dummy Rocket Save: FIRED", ColorRGBA(1.0f, 0.6f, 0.2f, 1.0f));
}

void CArgon::ConToggleDummyRocketSave(IConsole::IResult *pResult, void *pUserData)
{
	CArgon *pThis = (CArgon *)pUserData;
	g_Config.m_ClArgonRocketSaveDummy ^= 1;
	pThis->Notify(g_Config.m_ClArgonRocketSaveDummy ? "Dummy Rocket Save: ON" : "Dummy Rocket Save: OFF",
		g_Config.m_ClArgonRocketSaveDummy ? ColorRGBA(1.0f, 0.6f, 0.2f, 1.0f) : ColorRGBA(0.9f, 0.3f, 0.3f, 1.0f));
}

void CArgon::ConKeyAvoidFreeze(IConsole::IResult *pResult, void *pUserData)
{
	if(pResult->GetInteger(0))
	{
		ConAvoidFreeze(pResult, pUserData);
	}
}

void CArgon::ConAvoidFreeze(IConsole::IResult *pResult, void *pUserData)
{
	CArgon *pThis = (CArgon *)pUserData;
	g_Config.m_ClArgonAvoidFreeze ^= 1;
	pThis->Notify(g_Config.m_ClArgonAvoidFreeze ? "Avoid Freeze: ON" : "Avoid Freeze: OFF",
		g_Config.m_ClArgonAvoidFreeze ? ColorRGBA(0.2f, 0.9f, 0.4f, 1.0f) : ColorRGBA(0.9f, 0.3f, 0.3f, 1.0f));
}

void CArgon::ConKeyAimbot(IConsole::IResult *pResult, void *pUserData)
{
	if(pResult->GetInteger(0))
	{
		ConAimbot(pResult, pUserData);
	}
}

void CArgon::ConAimbot(IConsole::IResult *pResult, void *pUserData)
{
	CArgon *pThis = (CArgon *)pUserData;
	g_Config.m_ClArgonAimbot ^= 1;
	char aBuf[64];
	str_format(aBuf, sizeof(aBuf), "Aimbot: %s (%s)",
		g_Config.m_ClArgonAimbot ? "ON" : "OFF",
		g_Config.m_ClArgonAimbotSilent ? "Silent" : "Snapping");
	pThis->Notify(aBuf, g_Config.m_ClArgonAimbot ? ColorRGBA(1.0f, 0.65f, 0.05f, 1.0f) : ColorRGBA(0.9f, 0.3f, 0.3f, 1.0f));
}

void CArgon::ConKeyAutoUnfreeze(IConsole::IResult *pResult, void *pUserData)
{
	if(pResult->GetInteger(0))
	{
		ConAutoUnfreeze(pResult, pUserData);
	}
}

void CArgon::ConAutoUnfreeze(IConsole::IResult *pResult, void *pUserData)
{
	CArgon *pThis = (CArgon *)pUserData;
	g_Config.m_ClArgonAutoUnfreeze ^= 1;
	pThis->Notify(g_Config.m_ClArgonAutoUnfreeze ? "Auto Unfreeze: ON" : "Auto Unfreeze: OFF",
		g_Config.m_ClArgonAutoUnfreeze ? ColorRGBA(0.2f, 0.8f, 1.0f, 1.0f) : ColorRGBA(0.9f, 0.3f, 0.3f, 1.0f));
}

void CArgon::ConKeySelfUnfreeze(IConsole::IResult *pResult, void *pUserData)
{
	if(pResult->GetInteger(0))
	{
		ConSelfUnfreeze(pResult, pUserData);
	}
}

void CArgon::ConSelfUnfreeze(IConsole::IResult *pResult, void *pUserData)
{
	CArgon *pThis = (CArgon *)pUserData;
	g_Config.m_ClArgonSelfAutoUnfreeze ^= 1;
	pThis->Notify(g_Config.m_ClArgonSelfAutoUnfreeze ? "Self Unfreeze: ON" : "Self Unfreeze: OFF",
		g_Config.m_ClArgonSelfAutoUnfreeze ? ColorRGBA(0.3f, 0.8f, 1.0f, 1.0f) : ColorRGBA(0.9f, 0.3f, 0.3f, 1.0f));
}

void CArgon::ConKeyDummyAssist(IConsole::IResult *pResult, void *pUserData)
{
	if(pResult->GetInteger(0))
	{
		ConDummyAssist(pResult, pUserData);
	}
}

void CArgon::ConDummyAssist(IConsole::IResult *pResult, void *pUserData)
{
	CArgon *pThis = (CArgon *)pUserData;
	g_Config.m_ClArgonAutoUnfreezeDummy ^= 1;
	pThis->Notify(g_Config.m_ClArgonAutoUnfreezeDummy ? "Dummy Assist: ON" : "Dummy Assist: OFF",
		g_Config.m_ClArgonAutoUnfreezeDummy ? ColorRGBA(0.3f, 0.8f, 1.0f, 1.0f) : ColorRGBA(0.9f, 0.3f, 0.3f, 1.0f));
}

void CArgon::ConToggleMainAssistDummy(IConsole::IResult *pResult, void *pUserData)
{
	CArgon *pThis = (CArgon *)pUserData;
	g_Config.m_ClArgonMainAssistDummy ^= 1;
	pThis->Notify(g_Config.m_ClArgonMainAssistDummy ? "Main Assists Dummy: ON" : "Main Assists Dummy: OFF (Only Dummy Assists)",
		g_Config.m_ClArgonMainAssistDummy ? ColorRGBA(0.3f, 0.8f, 1.0f, 1.0f) : ColorRGBA(0.9f, 0.4f, 0.4f, 1.0f));
}

void CArgon::ConKeyDummyAssistMove(IConsole::IResult *pResult, void *pUserData)
{
	if(pResult->GetInteger(0))
	{
		ConDummyAssistMove(pResult, pUserData);
	}
}

void CArgon::ConDummyAssistMove(IConsole::IResult *pResult, void *pUserData)
{
	CArgon *pThis = (CArgon *)pUserData;
	g_Config.m_ClArgonDummyAssistMove ^= 1;
	pThis->Notify(g_Config.m_ClArgonDummyAssistMove ? "Dummy Move Assist: ON" : "Dummy Move Assist: OFF",
		g_Config.m_ClArgonDummyAssistMove ? ColorRGBA(0.3f, 0.8f, 1.0f, 1.0f) : ColorRGBA(0.9f, 0.3f, 0.3f, 1.0f));
}

void CArgon::ConKeyDummyAssistHook(IConsole::IResult *pResult, void *pUserData)
{
	if(pResult->GetInteger(0))
	{
		ConDummyAssistHook(pResult, pUserData);
	}
}

void CArgon::ConDummyAssistHook(IConsole::IResult *pResult, void *pUserData)
{
	CArgon *pThis = (CArgon *)pUserData;
	g_Config.m_ClArgonDummyAssistHook ^= 1;
	pThis->Notify(g_Config.m_ClArgonDummyAssistHook ? "Dummy Hook Save: ON" : "Dummy Hook Save: OFF",
		g_Config.m_ClArgonDummyAssistHook ? ColorRGBA(0.3f, 0.9f, 0.4f, 1.0f) : ColorRGBA(0.9f, 0.3f, 0.3f, 1.0f));
}

void CArgon::ConKeyDummyEvasion(IConsole::IResult *pResult, void *pUserData)
{
	if(pResult->GetInteger(0))
	{
		ConDummyEvasion(pResult, pUserData);
	}
}

void CArgon::ConDummyEvasion(IConsole::IResult *pResult, void *pUserData)
{
	CArgon *pThis = (CArgon *)pUserData;
	g_Config.m_ClArgonDummyEvasion ^= 1;
	pThis->Notify(g_Config.m_ClArgonDummyEvasion ? "Dummy Evasion / Anti-Block: ON" : "Dummy Evasion / Anti-Block: OFF",
		g_Config.m_ClArgonDummyEvasion ? ColorRGBA(0.3f, 0.9f, 0.4f, 1.0f) : ColorRGBA(0.9f, 0.3f, 0.3f, 1.0f));
}

void CArgon::ConVisuals(IConsole::IResult *pResult, void *pUserData)
{
	CArgon *pThis = (CArgon *)pUserData;
	g_Config.m_ClArgonAutoUnfreezeVisual ^= 1;
	pThis->Notify(g_Config.m_ClArgonAutoUnfreezeVisual ? "Visuals: ON" : "Visuals: OFF",
		g_Config.m_ClArgonAutoUnfreezeVisual ? ColorRGBA(0.4f, 0.9f, 1.0f, 1.0f) : ColorRGBA(0.8f, 0.8f, 0.8f, 1.0f));
}

void CArgon::ConBlockVisuals(IConsole::IResult *pResult, void *pUserData)
{
	CArgon *pThis = (CArgon *)pUserData;
	g_Config.m_ClArgonBlockVisuals ^= 1;
	char aBuf[64];
	str_format(aBuf, sizeof(aBuf), "Block Bot Lines/Visuals: %s", g_Config.m_ClArgonBlockVisuals ? "ON" : "OFF");
	pThis->Notify(aBuf, g_Config.m_ClArgonBlockVisuals ? ColorRGBA(0.4f, 1.0f, 0.4f, 1.0f) : ColorRGBA(1.0f, 0.4f, 0.4f, 1.0f));
	pThis->GameClient()->m_Chat.AddColoredLine(aBuf, g_Config.m_ClArgonBlockVisuals ? ColorRGBA(0.4f, 1.0f, 0.4f, 1.0f) : ColorRGBA(1.0f, 0.4f, 0.4f, 1.0f));
}

void CArgon::ConToggleSilentAim(IConsole::IResult *pResult, void *pUserData)
{
	CArgon *pThis = (CArgon *)pUserData;
	g_Config.m_ClArgonAimbotSilent ^= 1;
	pThis->Notify(g_Config.m_ClArgonAimbotSilent ? "Silent Aim: ENABLED" : "Silent Aim: DISABLED",
		g_Config.m_ClArgonAimbotSilent ? ColorRGBA(0.3f, 0.85f, 1.0f, 1.0f) : ColorRGBA(1.0f, 0.65f, 0.05f, 1.0f));
}

void CArgon::ConToggleHookAim(IConsole::IResult *pResult, void *pUserData)
{
	CArgon *pThis = (CArgon *)pUserData;
	g_Config.m_ClArgonAimbotHook ^= 1;
	pThis->Notify(g_Config.m_ClArgonAimbotHook ? "Hook Aimbot: ENABLED" : "Hook Aimbot: DISABLED",
		g_Config.m_ClArgonAimbotHook ? ColorRGBA(0.2f, 0.9f, 0.4f, 1.0f) : ColorRGBA(0.9f, 0.3f, 0.3f, 1.0f));
}

void CArgon::ConToggleTargetBoxes(IConsole::IResult *pResult, void *pUserData)
{
	CArgon *pThis = (CArgon *)pUserData;
	g_Config.m_ClArgonAimbotTargetBoxes ^= 1;
	pThis->Notify(g_Config.m_ClArgonAimbotTargetBoxes ? "Target Boxes: ON" : "Target Boxes: OFF",
		g_Config.m_ClArgonAimbotTargetBoxes ? ColorRGBA(1.0f, 0.65f, 0.05f, 1.0f) : ColorRGBA(0.7f, 0.7f, 0.7f, 1.0f));
}

void CArgon::ConToggleWallCheck(IConsole::IResult *pResult, void *pUserData)
{
	CArgon *pThis = (CArgon *)pUserData;
	g_Config.m_ClArgonAimbotWallCheck ^= 1;
	pThis->Notify(g_Config.m_ClArgonAimbotWallCheck ? "Wall Check: ON" : "Wall Check: OFF",
		g_Config.m_ClArgonAimbotWallCheck ? ColorRGBA(0.2f, 0.9f, 0.4f, 1.0f) : ColorRGBA(0.9f, 0.3f, 0.3f, 1.0f));
}

void CArgon::ConWar(IConsole::IResult *pResult, void *pUserData)
{
	CArgon *pThis = (CArgon *)pUserData;
	const char *pName = pResult->NumArguments() > 0 ? pResult->GetString(0) : "";
	pThis->AddWarPlayer(pName);
}

void CArgon::ConUnwar(IConsole::IResult *pResult, void *pUserData)
{
	CArgon *pThis = (CArgon *)pUserData;
	const char *pName = pResult->NumArguments() > 0 ? pResult->GetString(0) : "";
	pThis->RemoveWarPlayer(pName);
}

void CArgon::ConWarList(IConsole::IResult *pResult, void *pUserData)
{
	CArgon *pThis = (CArgon *)pUserData;
	pThis->PrintWarList();
}

void CArgon::ConKeyAutoAled(IConsole::IResult *pResult, void *pUserData)
{
	if(pResult->GetInteger(0))
	{
		ConAutoAled(pResult, pUserData);
	}
}

void CArgon::ConAutoAled(IConsole::IResult *pResult, void *pUserData)
{
	CArgon *pThis = (CArgon *)pUserData;
	g_Config.m_ClArgonAutoAled ^= 1;
	pThis->Notify(g_Config.m_ClArgonAutoAled ? "Auto Aled: ENABLED" : "Auto Aled: DISABLED",
		g_Config.m_ClArgonAutoAled ? ColorRGBA(0.2f, 1.0f, 0.5f, 1.0f) : ColorRGBA(0.9f, 0.3f, 0.3f, 1.0f));
}

void CArgon::ConTeam(IConsole::IResult *pResult, void *pUserData)
{
	CArgon *pThis = (CArgon *)pUserData;
	const char *pName = pResult->NumArguments() > 0 ? pResult->GetString(0) : "";
	pThis->AddTeamPlayer(pName);
}

void CArgon::ConUnteam(IConsole::IResult *pResult, void *pUserData)
{
	CArgon *pThis = (CArgon *)pUserData;
	const char *pName = pResult->NumArguments() > 0 ? pResult->GetString(0) : "";
	pThis->RemoveTeamPlayer(pName);
}

void CArgon::ConOptimize(IConsole::IResult *pResult, void *pUserData)
{
	CArgon *pThis = (CArgon *)pUserData;

	// Competitive smoothness & high FPS optimization
	g_Config.m_ClPredict = 1;
	g_Config.m_ClPredictDummy = 1;
	g_Config.m_ClAntiPing = 1;
	g_Config.m_ClAntiPingSmooth = 1; // Smooth interpolated movement of other tees
	g_Config.m_ClAntiPingPreInput = 1; // Responsive pre-input prediction
	g_Config.m_ClSubTickAiming = 1; // Sub-tick aiming precision
	g_Config.m_ClDyncamSmoothness = 50; // Smooth camera interpolation
	g_Config.m_ClDyncamStabilizing = 50;
	g_Config.m_GfxVsync = 0; // 0 VSync for absolute minimum input latency
	g_Config.m_GfxFsaaSamples = 0; // 0 MSAA to eliminate GPU render pass stalls
	g_Config.m_GfxAsyncRenderOld = 1; // Async frame pipeline
	g_Config.m_GfxRefreshRate = 0; // Uncap render framerate
	g_Config.m_ClRefreshRate = 0; // Uncap game ticks / updates
	g_Config.m_ClShowfps = 1; // Show FPS counter in top-right

	pThis->Notify("Argon: Max Smoothness & High FPS Profile Active!", ColorRGBA(0.2f, 1.0f, 0.5f, 1.0f));
}

void CArgon::SwitchDummyPreset(int Slot)
{
	if(Slot < 1 || Slot > 4)
		return;

	g_Config.m_ClArgonDummySlot = Slot;

	const char *pName = (Slot == 1) ? g_Config.m_ClArgonDummyName1 :
			    (Slot == 2) ? g_Config.m_ClArgonDummyName2 :
			    (Slot == 3) ? g_Config.m_ClArgonDummyName3 :
					  g_Config.m_ClArgonDummyName4;
	const char *pClan = (Slot == 1) ? g_Config.m_ClArgonDummyClan1 :
			    (Slot == 2) ? g_Config.m_ClArgonDummyClan2 :
			    (Slot == 3) ? g_Config.m_ClArgonDummyClan3 :
					  g_Config.m_ClArgonDummyClan4;
	const char *pSkin = (Slot == 1) ? g_Config.m_ClArgonDummySkin1 :
			    (Slot == 2) ? g_Config.m_ClArgonDummySkin2 :
			    (Slot == 3) ? g_Config.m_ClArgonDummySkin3 :
					  g_Config.m_ClArgonDummySkin4;

	str_copy(g_Config.m_ClDummyName, pName);
	str_copy(g_Config.m_ClDummyClan, pClan);
	str_copy(g_Config.m_ClDummySkin, pSkin);

	if(Client()->DummyConnected())
	{
		GameClient()->SendDummyInfo(false);
	}

	char aBuf[128];
	str_format(aBuf, sizeof(aBuf), "Dummy Profile set to #%d (%s)", Slot, pName);
	Notify(aBuf, ColorRGBA(0.2f, 1.0f, 0.5f, 1.0f));
}

void CArgon::CycleDummyPreset()
{
	int NextSlot = (g_Config.m_ClArgonDummySlot % 4) + 1;
	SwitchDummyPreset(NextSlot);
}

void CArgon::LaunchDummyInstance(int Slot)
{
	if(Slot < 1 || Slot > 4)
		Slot = g_Config.m_ClArgonDummySlot;

	const char *pName = (Slot == 1) ? g_Config.m_ClArgonDummyName1 :
			    (Slot == 2) ? g_Config.m_ClArgonDummyName2 :
			    (Slot == 3) ? g_Config.m_ClArgonDummyName3 :
					  g_Config.m_ClArgonDummyName4;
	const char *pClan = (Slot == 1) ? g_Config.m_ClArgonDummyClan1 :
			    (Slot == 2) ? g_Config.m_ClArgonDummyClan2 :
			    (Slot == 3) ? g_Config.m_ClArgonDummyClan3 :
					  g_Config.m_ClArgonDummyClan4;

	const char *pServerAddr = Client()->ConnectAddressString();
	char aScriptBuf[512];
	if(pServerAddr && pServerAddr[0] != '\0')
	{
		str_format(aScriptBuf, sizeof(aScriptBuf), "player_name \"%s\"; player_clan \"%s\"; connect %s", pName, pClan, pServerAddr);
	}
	else
	{
		str_format(aScriptBuf, sizeof(aScriptBuf), "player_name \"%s\"; player_clan \"%s\"", pName, pClan);
	}

	const char *apArgs[1] = {aScriptBuf};
	PROCESS Proc = process_execute("ArgonClient.exe", EShellExecuteWindowState::FOREGROUND, apArgs, 1);
	if(Proc == INVALID_PROCESS)
	{
		process_execute("DDNet.exe", EShellExecuteWindowState::FOREGROUND, apArgs, 1);
	}

	char aMsg[128];
	str_format(aMsg, sizeof(aMsg), "Launched Dummy #%d (%s)!", Slot, pName);
	Notify(aMsg, ColorRGBA(0.2f, 1.0f, 0.4f, 1.0f));
}

void CArgon::ConDummySlot(IConsole::IResult *pResult, void *pUserData)
{
	CArgon *pThis = (CArgon *)pUserData;
	if(pResult->NumArguments() > 0)
	{
		pThis->SwitchDummyPreset(pResult->GetInteger(0));
	}
	else
	{
		char aBuf[64];
		str_format(aBuf, sizeof(aBuf), "Active Dummy Slot: #%d", g_Config.m_ClArgonDummySlot);
		pThis->Notify(aBuf, ColorRGBA(0.3f, 0.9f, 1.0f, 1.0f));
	}
}

void CArgon::ConSwitchDummy(IConsole::IResult *pResult, void *pUserData)
{
	ConDummySlot(pResult, pUserData);
}

void CArgon::ConCycleDummy(IConsole::IResult *pResult, void *pUserData)
{
	CArgon *pThis = (CArgon *)pUserData;
	pThis->CycleDummyPreset();
}

void CArgon::ConDummyControl(IConsole::IResult *pResult, void *pUserData)
{
	CArgon *pThis = (CArgon *)pUserData;
	if(pResult->NumArguments() > 0 && !pResult->GetInteger(0))
		return;

	if(!pThis->Client()->DummyConnected())
	{
		pThis->Notify("Dummy not connected. Connecting...", ColorRGBA(1.0f, 0.8f, 0.2f, 1.0f));
		pThis->Client()->DummyConnect();
		return;
	}
	g_Config.m_ClDummy ^= 1;
	char aBuf[64];
	str_format(aBuf, sizeof(aBuf), "Active Control: %s", g_Config.m_ClDummy ? "DUMMY" : "MAIN");
	pThis->Notify(aBuf, g_Config.m_ClDummy ? ColorRGBA(1.0f, 0.6f, 0.2f, 1.0f) : ColorRGBA(0.2f, 1.0f, 0.5f, 1.0f));
}

void CArgon::ConLaunchDummy(IConsole::IResult *pResult, void *pUserData)
{
	CArgon *pThis = (CArgon *)pUserData;
	int Slot = pResult->NumArguments() > 0 ? pResult->GetInteger(0) : g_Config.m_ClArgonDummySlot;
	pThis->LaunchDummyInstance(Slot);
}

void CArgon::OnConsoleInit()
{
	// Rocketgun Save
	Console()->Register("+argon_rocket_save", "", CFGFLAG_CLIENT, ConKeyRocketSave, this, "Toggle Auto Rocketgun Save");
	Console()->Register("argon_rocket_save", "", CFGFLAG_CLIENT, ConRocketSave, this, "Execute Rocketgun Save once");
	Console()->Register("argon_toggle_rocketsave", "", CFGFLAG_CLIENT, ConToggleRocketSave, this, "Toggle Auto Rocketgun Save");

	Console()->Register("+argon_dummy_rocket_save", "", CFGFLAG_CLIENT, ConKeyDummyRocketSave, this, "Toggle Dummy Auto Rocketgun Save");
	Console()->Register("argon_dummy_rocket_save", "", CFGFLAG_CLIENT, ConDummyRocketSave, this, "Execute Dummy Rocketgun Save once");
	Console()->Register("argon_toggle_dummy_rocketsave", "", CFGFLAG_CLIENT, ConToggleDummyRocketSave, this, "Toggle Dummy Auto Rocketgun Save");

	// Auto Aled (Hammer rescue)
	Console()->Register("+argon_auto_aled", "", CFGFLAG_CLIENT, ConKeyAutoAled, this, "Toggle Auto Aled (hammer rescue)");
	Console()->Register("argon_auto_aled", "", CFGFLAG_CLIENT, ConAutoAled, this, "Toggle Auto Aled (hammer rescue)");
	Console()->Register("argon_toggle_auto_aled", "", CFGFLAG_CLIENT, ConAutoAled, this, "Toggle Auto Aled (hammer rescue)");

	// Avoid Freeze
	Console()->Register("+argon_avoid_freeze", "", CFGFLAG_CLIENT, ConKeyAvoidFreeze, this, "Toggle Avoid Freeze protection");
	Console()->Register("argon_avoid_freeze", "", CFGFLAG_CLIENT, ConAvoidFreeze, this, "Toggle Avoid Freeze protection");

	// Aimbot (with krx_aimbot alias)
	Console()->Register("+argon_aimbot", "", CFGFLAG_CLIENT, ConKeyAimbot, this, "Toggle Argon Aimbot");
	Console()->Register("argon_aimbot", "", CFGFLAG_CLIENT, ConAimbot, this, "Toggle Argon Aimbot");
	Console()->Register("+krx_aimbot", "", CFGFLAG_CLIENT, ConKeyAimbot, this, "Toggle Argon Aimbot (alias)");
	Console()->Register("krx_aimbot", "", CFGFLAG_CLIENT, ConAimbot, this, "Toggle Argon Aimbot (alias)");
	Console()->Register("argon_toggle_silentaim", "", CFGFLAG_CLIENT, ConToggleSilentAim, this, "Toggle Silent Aimbot");
	Console()->Register("argon_toggle_hookaim", "", CFGFLAG_CLIENT, ConToggleHookAim, this, "Toggle Hook Aimbot");
	Console()->Register("argon_toggle_targetboxes", "", CFGFLAG_CLIENT, ConToggleTargetBoxes, this, "Toggle Target Box Visuals");
	Console()->Register("argon_toggle_wallcheck", "", CFGFLAG_CLIENT, ConToggleWallCheck, this, "Toggle Aimbot Wall Check");

	// War & Team List commands
	Console()->Register("war", "?r[name]", CFGFLAG_CLIENT, ConWar, this, "Add player to War list (!war <name>)");
	Console()->Register("unwar", "?r[name]", CFGFLAG_CLIENT, ConUnwar, this, "Remove player from War list (!unwar <name> / !unwar all)");
	Console()->Register("war_list", "", CFGFLAG_CLIENT, ConWarList, this, "Show all players in War list (!warlist)");
	Console()->Register("warlist", "", CFGFLAG_CLIENT, ConWarList, this, "Show all players in War list (!warlist)");
	Console()->Register("team", "?r[name]", CFGFLAG_CLIENT, ConTeam, this, "Add player to Team list (!team <name>)");
	Console()->Register("unteam", "?r[name]", CFGFLAG_CLIENT, ConUnteam, this, "Remove player from Team list (!unteam <name> / !unteam all)");

	// Auto Unfreeze & Assists
	Console()->Register("+argon_autounfreeze", "", CFGFLAG_CLIENT, ConKeyAutoUnfreeze, this, "Toggle Auto Unfreeze");
	Console()->Register("argon_autounfreeze", "", CFGFLAG_CLIENT, ConAutoUnfreeze, this, "Toggle Auto Unfreeze");
	Console()->Register("+argon_self_unfreeze", "", CFGFLAG_CLIENT, ConKeySelfUnfreeze, this, "Toggle Self Auto Unfreeze");
	Console()->Register("argon_self_unfreeze", "", CFGFLAG_CLIENT, ConSelfUnfreeze, this, "Toggle Self Auto Unfreeze");
	Console()->Register("+argon_dummy_assist", "", CFGFLAG_CLIENT, ConKeyDummyAssist, this, "Toggle Dummy Unfreeze Assist");
	Console()->Register("argon_dummy_assist", "", CFGFLAG_CLIENT, ConDummyAssist, this, "Toggle Dummy Unfreeze Assist");
	Console()->Register("argon_toggle_main_assist_dummy", "", CFGFLAG_CLIENT, ConToggleMainAssistDummy, this, "Toggle whether main player assists dummy with unfreezing");
	Console()->Register("argon_main_assist_dummy", "", CFGFLAG_CLIENT, ConToggleMainAssistDummy, this, "Toggle whether main player assists dummy with unfreezing");
	Console()->Register("+argon_dummy_assist_move", "", CFGFLAG_CLIENT, ConKeyDummyAssistMove, this, "Toggle Dummy Move Assist");
	Console()->Register("argon_dummy_assist_move", "", CFGFLAG_CLIENT, ConDummyAssistMove, this, "Toggle Dummy Move Assist");
	Console()->Register("+argon_dummy_assist_hook", "", CFGFLAG_CLIENT, ConKeyDummyAssistHook, this, "Toggle Dummy Hook Assist");
	Console()->Register("argon_dummy_assist_hook", "", CFGFLAG_CLIENT, ConDummyAssistHook, this, "Toggle Dummy Hook Assist");
	Console()->Register("+argon_dummy_evasion", "", CFGFLAG_CLIENT, ConKeyDummyEvasion, this, "Toggle Dummy Evasion / Anti-Block");
	Console()->Register("argon_dummy_evasion", "", CFGFLAG_CLIENT, ConDummyEvasion, this, "Toggle Dummy Evasion / Anti-Block");
	Console()->Register("+argon_dummy_blocker", "", CFGFLAG_CLIENT, ConKeyDummyBlocker, this, "Toggle Dummy Blocker / Bodyguard");
	Console()->Register("argon_dummy_blocker", "", CFGFLAG_CLIENT, ConDummyBlocker, this, "Toggle Dummy Blocker / Bodyguard");
	Console()->Register("+argon_block_bot", "", CFGFLAG_CLIENT, ConKeyBlockBot, this, "Toggle autonomous blocker bot (Main)");
	Console()->Register("argon_block_bot", "", CFGFLAG_CLIENT, ConBlockBot, this, "Toggle autonomous blocker bot (Main)");
	Console()->Register("argon_toggle_block_bot", "", CFGFLAG_CLIENT, ConBlockBot, this, "Toggle autonomous blocker bot (Main)");
	Console()->Register("argon_clear_block_learning", "", CFGFLAG_CLIENT, ConClearBlockLearning, this, "Clear learned block throw patterns");
	Console()->Register("argon_block_learning_info", "", CFGFLAG_CLIENT, ConBlockLearningInfo, this, "Show learned block patterns info");
	Console()->Register("argon_add_learned_block", "s[map] i[perch_x] i[perch_y] i[victim_x] i[victim_y] i[freeze_x] i[freeze_y] i[anchor_x] i[anchor_y] i[had_anchor] i[jumped] i[hammered] i[success_count] ?i[attempt_count] ?i[hook_ticks] ?i[release_dist] ?i[aim_x] ?i[aim_y] ?i[vel_x] ?i[vel_y] ?i[repo_x] ?i[repo_y] ?i[hmr_dist] ?i[hmr_delay] ?i[vic_vel_x] ?i[vic_vel_y] ?i[atk_vel_x] ?i[atk_vel_y] ?i[fail_count]", CFGFLAG_CLIENT, ConAddLearnedBlock, this, "Restore learned block throw maneuver");
	Console()->Register("argon_clear_danger_zones", "", CFGFLAG_CLIENT, ConClearDangerZones, this, "Clear learned danger zones / mistakes");
	Console()->Register("argon_danger_info", "", CFGFLAG_CLIENT, ConDangerInfo, this, "Show learned danger zones info");
	Console()->Register("argon_add_danger_zone", "s[map] i[vuln_x] i[vuln_y] i[threat_x] i[threat_y] i[freeze_x] i[freeze_y] i[count] ?s[killer]", CFGFLAG_CLIENT, ConAddDangerZone, this, "Restore learned danger zone");
	Console()->Register("argon_prune_garbage", "", CFGFLAG_CLIENT, ConPruneGarbage, this, "Prune low-efficiency/junk learned maneuvers");
	Console()->Register("argon_opponents", "", CFGFLAG_CLIENT, ConOpponentProfiles, this, "List profiled opponents and playstyle stats");
	Console()->Register("argon_clear_opponents", "", CFGFLAG_CLIENT, ConClearOpponentProfiles, this, "Clear opponent playstyle profiles");

	if(ConfigManager())
		ConfigManager()->RegisterCallback(ConfigSaveCallback, this, ConfigDomain::DDNET);

	// Visuals
	Console()->Register("argon_visuals", "", CFGFLAG_CLIENT, ConVisuals, this, "Toggle Argon visual indicators");
	Console()->Register("argon_block_visuals", "", CFGFLAG_CLIENT, ConBlockVisuals, this, "Toggle blocker bot visual lines and indicators");
	Console()->Register("argon_lines", "", CFGFLAG_CLIENT, ConBlockVisuals, this, "Toggle blocker bot visual lines and indicators");
	Console()->Register("argon_optimize", "", CFGFLAG_CLIENT, ConOptimize, this, "Apply competitive max smoothness & high-FPS settings preset");

	// Multi-Dummy commands (1-4 Dummies)
	Console()->Register("argon_dummy_slot", "?i[slot]", CFGFLAG_CLIENT, ConDummySlot, this, "Switch active dummy profile slot (1-4)");
	Console()->Register("argon_switch_dummy", "?i[slot]", CFGFLAG_CLIENT, ConSwitchDummy, this, "Switch active dummy profile slot (1-4)");
	Console()->Register("argon_cycle_dummy", "", CFGFLAG_CLIENT, ConCycleDummy, this, "Cycle to next dummy profile slot (1 -> 2 -> 3 -> 4)");
	Console()->Register("argon_dummy_control", "", CFGFLAG_CLIENT, ConDummyControl, this, "Toggle control between Main and Dummy");
	Console()->Register("+argon_dummy_control", "", CFGFLAG_CLIENT, ConDummyControl, this, "Toggle control between Main and Dummy");
	Console()->Register("argon_launch_dummy", "?i[slot]", CFGFLAG_CLIENT, ConLaunchDummy, this, "Launch a dummy game client instance connecting to current server");

	m_Tas.Init(GameClient(), this);
	m_Tas.OnConsoleInit(Console());
}

bool CArgon::IsWarPlayer(int ClientId) const
{
	if(ClientId < 0 || ClientId >= MAX_CLIENTS)
		return false;

	int MainCid = GameClient()->m_aLocalIds[0];
	int DummyCid = GameClient()->m_aLocalIds[1];
	if(ClientId == MainCid || ClientId == DummyCid)
		return false;

	// Teammates in the same DDNet team (if in team > 0) are NEVER War targets!
	int LocalTeam = GameClient()->m_Teams.Team(MainCid);
	if(LocalTeam > 0 && GameClient()->m_Teams.SameTeam(MainCid, ClientId))
		return false;

	if(g_Config.m_ClArgonAimbotIgnoreFriends && GameClient()->m_aClients[ClientId].m_Friend)
		return false;

	const auto &Data = GameClient()->m_WarList.GetWarData(ClientId);
	// In TClient: index 1 is "enemy", index 2 is "team".
	// If player is assigned to the "team" group, they are a FRIEND/TEAMMATE, NEVER War!
	if(Data.m_WarGroupMatches.size() > 2 && Data.m_WarGroupMatches[2])
		return false;

	// Check if marked in the Enemy war group!
	if(Data.m_WarGroupMatches.size() > 1 && Data.m_WarGroupMatches[1])
		return true;

	// Check against explicit enemy/war entries in war list
	for(const auto &Entry : GameClient()->m_WarList.m_vWarEntries)
	{
		if(Entry.m_pWarType && str_comp_nocase(Entry.m_pWarType->m_aWarName, "team") == 0)
			continue;

		bool NameMatch = str_comp(GameClient()->m_aClients[ClientId].m_aName, Entry.m_aName) == 0 && Entry.m_aName[0] != '\0';
		bool ClanMatch = str_comp(GameClient()->m_aClients[ClientId].m_aClan, Entry.m_aClan) == 0 && Entry.m_aClan[0] != '\0';
		if(NameMatch || ClanMatch)
			return true;
	}

	return false;
}

void CArgon::AddWarPlayer(const char *pName)
{
	char aTargetName[MAX_NAME_LENGTH] = "";
	if(pName && pName[0] != '\0')
	{
		str_copy(aTargetName, pName);
	}
	else
	{
		int Dummy = g_Config.m_ClDummy;
		int LockedCid = m_aAimbotTargetCid[Dummy];
		if(m_aAimbotLocked[Dummy] && LockedCid >= 0 && LockedCid < MAX_CLIENTS && GameClient()->m_aClients[LockedCid].m_Active)
		{
			str_copy(aTargetName, GameClient()->m_aClients[LockedCid].m_aName);
		}
		else
		{
			Notify("!war: Specify player name (e.g. !war PlayerName)", ColorRGBA(1.0f, 0.4f, 0.4f, 1.0f));
			return;
		}
	}

	// Remove from Team group if previously added
	GameClient()->m_WarList.RemoveWarEntryInGame(2, aTargetName, false);
	GameClient()->m_WarList.AddWarEntryInGame(1, aTargetName, "Enemy", false);
	GameClient()->m_WarList.UpdateWarPlayers();

	char aBuf[128];
	str_format(aBuf, sizeof(aBuf), "[WAR] Added '%s' to War list!", aTargetName);
	Notify(aBuf, ColorRGBA(1.0f, 0.2f, 0.2f, 1.0f));

	char aChatMsg[160];
	str_format(aChatMsg, sizeof(aChatMsg), "⚔ Added '%s' to War list", aTargetName);
	GameClient()->m_Chat.AddColoredLine(aChatMsg, ColorRGBA(1.0f, 0.3f, 0.3f, 1.0f));
}

void CArgon::RemoveWarPlayer(const char *pName)
{
	char aTargetName[MAX_NAME_LENGTH] = "";
	if(pName && pName[0] != '\0')
	{
		str_copy(aTargetName, pName);
	}
	else
	{
		int Dummy = g_Config.m_ClDummy;
		int LockedCid = m_aAimbotTargetCid[Dummy];
		if(m_aAimbotLocked[Dummy] && LockedCid >= 0 && LockedCid < MAX_CLIENTS && GameClient()->m_aClients[LockedCid].m_Active)
		{
			str_copy(aTargetName, GameClient()->m_aClients[LockedCid].m_aName);
		}
		else
		{
			Notify("!unwar: Specify name or 'all' (e.g. !unwar PlayerName / !unwar all)", ColorRGBA(1.0f, 0.4f, 0.4f, 1.0f));
			return;
		}
	}

	if(str_comp_nocase(aTargetName, "all") == 0 || str_comp_nocase(aTargetName, "clear") == 0)
	{
		ClearWarList();
		return;
	}

	GameClient()->m_WarList.RemoveWarEntryInGame(1, aTargetName, false);
	auto &vEntries = GameClient()->m_WarList.m_vWarEntries;
	for(auto it = vEntries.begin(); it != vEntries.end();)
	{
		if(str_find_nocase(it->m_aName, aTargetName) != nullptr && it->m_pWarType && str_comp_nocase(it->m_pWarType->m_aWarName, "enemy") == 0)
			it = vEntries.erase(it);
		else
			++it;
	}
	GameClient()->m_WarList.UpdateWarPlayers();

	char aBuf[128];
	str_format(aBuf, sizeof(aBuf), "[WAR] Removed '%s' from War list!", aTargetName);
	Notify(aBuf, ColorRGBA(0.4f, 0.9f, 0.4f, 1.0f));

	char aChatMsg[160];
	str_format(aChatMsg, sizeof(aChatMsg), "✓ Removed '%s' from War list", aTargetName);
	GameClient()->m_Chat.AddColoredLine(aChatMsg, ColorRGBA(0.4f, 0.9f, 0.4f, 1.0f));
}

void CArgon::ClearWarList()
{
	auto &vEntries = GameClient()->m_WarList.m_vWarEntries;
	for(auto it = vEntries.begin(); it != vEntries.end();)
	{
		if(it->m_pWarType && str_comp_nocase(it->m_pWarType->m_aWarName, "enemy") == 0)
			it = vEntries.erase(it);
		else
			++it;
	}
	GameClient()->m_WarList.UpdateWarPlayers();
	Notify("[WAR] Cleared entire War list!", ColorRGBA(0.3f, 0.85f, 1.0f, 1.0f));
	GameClient()->m_Chat.AddColoredLine("✓ War list cleared.", ColorRGBA(0.3f, 0.85f, 1.0f, 1.0f));
}

void CArgon::PrintWarList()
{
	const auto &vEntries = GameClient()->m_WarList.m_vWarEntries;
	int Count = 0;
	for(const auto &Entry : vEntries)
	{
		if(Entry.m_pWarType && str_comp_nocase(Entry.m_pWarType->m_aWarName, "enemy") == 0)
			Count++;
	}

	if(Count == 0)
	{
		GameClient()->m_Chat.AddColoredLine("⚔ War list is empty.", ColorRGBA(0.8f, 0.8f, 0.8f, 1.0f));
		Notify("War list is empty.", ColorRGBA(0.8f, 0.8f, 0.8f, 1.0f));
		return;
	}

	char aBuf[512];
	str_format(aBuf, sizeof(aBuf), "⚔ War List (%d enemies):", Count);
	GameClient()->m_Chat.AddColoredLine(aBuf, ColorRGBA(1.0f, 0.35f, 0.35f, 1.0f));

	for(const auto &Entry : vEntries)
	{
		if(Entry.m_pWarType && str_comp_nocase(Entry.m_pWarType->m_aWarName, "enemy") == 0)
		{
			char aLine[128];
			str_format(aLine, sizeof(aLine), " - %s", Entry.m_aName);
			GameClient()->m_Chat.AddColoredLine(aLine, ColorRGBA(1.0f, 0.6f, 0.6f, 1.0f));
		}
	}
}

void CArgon::AddTeamPlayer(const char *pName)
{
	char aTargetName[MAX_NAME_LENGTH] = "";
	if(pName && pName[0] != '\0')
	{
		str_copy(aTargetName, pName);
	}
	else
	{
		int Dummy = g_Config.m_ClDummy;
		int LockedCid = m_aAimbotTargetCid[Dummy];
		if(m_aAimbotLocked[Dummy] && LockedCid >= 0 && LockedCid < MAX_CLIENTS && GameClient()->m_aClients[LockedCid].m_Active)
		{
			str_copy(aTargetName, GameClient()->m_aClients[LockedCid].m_aName);
		}
		else
		{
			Notify("!team: Specify player name (e.g. !team PlayerName)", ColorRGBA(1.0f, 0.4f, 0.4f, 1.0f));
			return;
		}
	}

	// Remove from War group if previously added
	GameClient()->m_WarList.RemoveWarEntryInGame(1, aTargetName, false);
	GameClient()->m_WarList.AddWarEntryInGame(2, aTargetName, "Team", false);
	GameClient()->m_WarList.UpdateWarPlayers();

	char aBuf[128];
	str_format(aBuf, sizeof(aBuf), "[TEAM] Added '%s' to Teammates!", aTargetName);
	Notify(aBuf, ColorRGBA(0.2f, 0.9f, 0.4f, 1.0f));

	char aChatMsg[160];
	str_format(aChatMsg, sizeof(aChatMsg), "🤝 Added '%s' to Teammates list", aTargetName);
	GameClient()->m_Chat.AddColoredLine(aChatMsg, ColorRGBA(0.3f, 1.0f, 0.5f, 1.0f));
}

void CArgon::RemoveTeamPlayer(const char *pName)
{
	char aTargetName[MAX_NAME_LENGTH] = "";
	if(pName && pName[0] != '\0')
	{
		str_copy(aTargetName, pName);
	}
	else
	{
		int Dummy = g_Config.m_ClDummy;
		int LockedCid = m_aAimbotTargetCid[Dummy];
		if(m_aAimbotLocked[Dummy] && LockedCid >= 0 && LockedCid < MAX_CLIENTS && GameClient()->m_aClients[LockedCid].m_Active)
		{
			str_copy(aTargetName, GameClient()->m_aClients[LockedCid].m_aName);
		}
		else
		{
			Notify("!unteam: Specify name or 'all' (e.g. !unteam PlayerName / !unteam all)", ColorRGBA(1.0f, 0.4f, 0.4f, 1.0f));
			return;
		}
	}

	if(str_comp_nocase(aTargetName, "all") == 0 || str_comp_nocase(aTargetName, "clear") == 0)
	{
		ClearTeamList();
		return;
	}

	GameClient()->m_WarList.RemoveWarEntryInGame(2, aTargetName, false);
	auto &vEntries = GameClient()->m_WarList.m_vWarEntries;
	for(auto it = vEntries.begin(); it != vEntries.end();)
	{
		if(str_find_nocase(it->m_aName, aTargetName) != nullptr && it->m_pWarType && str_comp_nocase(it->m_pWarType->m_aWarName, "team") == 0)
			it = vEntries.erase(it);
		else
			++it;
	}
	GameClient()->m_WarList.UpdateWarPlayers();

	char aBuf[128];
	str_format(aBuf, sizeof(aBuf), "[TEAM] Removed '%s' from Teammates", aTargetName);
	Notify(aBuf, ColorRGBA(0.4f, 0.9f, 0.4f, 1.0f));

	char aChatMsg[160];
	str_format(aChatMsg, sizeof(aChatMsg), "✓ Removed '%s' from Teammates list", aTargetName);
	GameClient()->m_Chat.AddColoredLine(aChatMsg, ColorRGBA(0.4f, 0.9f, 0.4f, 1.0f));
}

void CArgon::ClearTeamList()
{
	auto &vEntries = GameClient()->m_WarList.m_vWarEntries;
	for(auto it = vEntries.begin(); it != vEntries.end();)
	{
		if(it->m_pWarType && str_comp_nocase(it->m_pWarType->m_aWarName, "team") == 0)
			it = vEntries.erase(it);
		else
			++it;
	}
	GameClient()->m_WarList.UpdateWarPlayers();
	Notify("[TEAM] Cleared Teammates list!", ColorRGBA(0.3f, 0.85f, 1.0f, 1.0f));
	GameClient()->m_Chat.AddColoredLine("✓ Teammates list cleared.", ColorRGBA(0.3f, 0.85f, 1.0f, 1.0f));
}

void CArgon::PrintTeamList()
{
	const auto &vEntries = GameClient()->m_WarList.m_vWarEntries;
	int Count = 0;
	for(const auto &Entry : vEntries)
	{
		if(Entry.m_pWarType && str_comp_nocase(Entry.m_pWarType->m_aWarName, "team") == 0)
			Count++;
	}

	if(Count == 0)
	{
		GameClient()->m_Chat.AddColoredLine("🤝 Teammates list is empty.", ColorRGBA(0.8f, 0.8f, 0.8f, 1.0f));
		Notify("Teammates list is empty.", ColorRGBA(0.8f, 0.8f, 0.8f, 1.0f));
		return;
	}

	char aBuf[512];
	str_format(aBuf, sizeof(aBuf), "🤝 Teammates List (%d players):", Count);
	GameClient()->m_Chat.AddColoredLine(aBuf, ColorRGBA(0.3f, 1.0f, 0.5f, 1.0f));

	for(const auto &Entry : vEntries)
	{
		if(Entry.m_pWarType && str_comp_nocase(Entry.m_pWarType->m_aWarName, "team") == 0)
		{
			char aLine[128];
			str_format(aLine, sizeof(aLine), " - %s", Entry.m_aName);
			GameClient()->m_Chat.AddColoredLine(aLine, ColorRGBA(0.5f, 1.0f, 0.6f, 1.0f));
		}
	}
}

bool CArgon::IsThirdBotClient(int ClientId, const char *pNameOverride) const
{
	if(g_Config.m_ClArgonAiThirdBot == 0 || ClientId < 0 || ClientId >= MAX_CLIENTS)
		return false;
	const int BridgeId = m_AiNodeBridge.ThirdBotClientId();
	if(BridgeId >= 0)
		return ClientId == BridgeId;
	const char *pName = pNameOverride ? pNameOverride : GameClient()->m_aClients[ClientId].m_aName;
	if(!pName || !pName[0])
		return false;
	const char *pThirdName = g_Config.m_ClArgonAiThirdName[0] ? g_Config.m_ClArgonAiThirdName : "ArgonBot3";
	if(str_comp_nocase(pName, pThirdName) == 0)
		return true;
	if(pName[0] == '(')
	{
		const char *p = pName + 1;
		while(*p >= '0' && *p <= '9')
			++p;
		if(p > pName + 1 && *p == ')' && p[1] != '\0')
		{
			const char *pBare = p + 1;
			const int BareLen = str_length(pBare);
			return str_comp_nocase(pBare, pThirdName) == 0 || (BareLen >= 4 && str_comp_nocase_num(pThirdName, pBare, BareLen) == 0);
		}
	}
	return false;
}

bool CArgon::IsTeamPlayer(int ClientId) const
{
	if(ClientId < 0 || ClientId >= MAX_CLIENTS)
		return false;

	int MainCid = GameClient()->m_aLocalIds[0];
	int DummyCid = GameClient()->m_aLocalIds[1];
	if(ClientId == MainCid || ClientId == DummyCid || IsThirdBotClient(ClientId))
		return true;

	const auto &Data = GameClient()->m_WarList.GetWarData(ClientId);
	if(Data.m_WarGroupMatches.size() > 2 && Data.m_WarGroupMatches[2])
		return true;

	for(const auto &Entry : GameClient()->m_WarList.m_vWarEntries)
	{
		if(Entry.m_pWarType && str_comp_nocase(Entry.m_pWarType->m_aWarName, "team") == 0)
		{
			bool NameMatch = str_comp(GameClient()->m_aClients[ClientId].m_aName, Entry.m_aName) == 0 && Entry.m_aName[0] != '\0';
			bool ClanMatch = str_comp(GameClient()->m_aClients[ClientId].m_aClan, Entry.m_aClan) == 0 && Entry.m_aClan[0] != '\0';
			if(NameMatch || ClanMatch)
				return true;
		}
	}

	return false;
}

bool CArgon::OnChatCommand(const char *pLine)
{
	if(!pLine || pLine[0] == '\0')
		return false;

	while(*pLine == ' ')
		pLine++;

	const bool IsExcl = (pLine[0] == '!');
	const bool IsSlash = (pLine[0] == '/');
	const bool IsDot = (pLine[0] == '.');
	if(!IsExcl && !IsSlash && !IsDot)
		return false;

	const char *pCmd = pLine + 1;
	while(*pCmd == ' ')
		pCmd++;

	if(const char *pRest = str_startswith_nocase(pCmd, "ai"))
	{
		if(*pRest == '\0' || *pRest == ' ')
		{
			while(*pRest == ' ')
				++pRest;
			int Slot = -1;
			if(const char *pMain = str_startswith_nocase(pRest, "main"))
			{
				if(*pMain == '\0' || *pMain == ' ')
				{
					Slot = 0;
					pRest = pMain;
					while(*pRest == ' ')
						++pRest;
				}
			}
			else if(const char *pDummy = str_startswith_nocase(pRest, "dummy"))
			{
				if(*pDummy == '\0' || *pDummy == ' ')
				{
					Slot = 1;
					pRest = pDummy;
					while(*pRest == ' ')
						++pRest;
				}
			}
			else if(const char *pBot3 = str_startswith_nocase(pRest, "bot3"))
			{
				if(*pBot3 == '\0' || *pBot3 == ' ')
				{
					Slot = 2;
					pRest = pBot3;
					while(*pRest == ' ')
						++pRest;
				}
			}
			else if(const char *pThree = str_startswith_nocase(pRest, "3"))
			{
				if(*pThree == '\0' || *pThree == ' ')
				{
					Slot = 2;
					pRest = pThree;
					while(*pRest == ' ')
						++pRest;
				}
			}
			bool Sent = false;
			for(int i = 0; i < NUM_DUMMIES; ++i)
				if((Slot < 0 || Slot == i) && m_AiNodeBridge.SendCommand(g_Config.m_ClDummy ^ i, *pRest ? pRest : "where"))
					Sent = true;
			if((Slot < 0 || Slot == 2) && m_AiNodeBridge.SendCommand(2, *pRest ? pRest : "where"))
				Sent = true;
			if(!Sent)
				GameClient()->m_Chat.Echo("[AI] Enable main, dummy, or 3rd bot first and wait for DDNet-AI to start.");
			return true;
		}
	}

	if(const char *pRest = str_startswith_nocase(pCmd, "wb"))
	{
		if(*pRest == '\0' || *pRest == ' ')
		{
			while(*pRest == ' ')
				pRest++;
			if(str_startswith_nocase(pRest, "left") || str_startswith_nocase(pRest, "l"))
			{
				g_Config.m_ClArgonAiMode = 2;
				Notify("DDNet-AI Mode: LEFT WB (Левое ВБ)", ColorRGBA(0.3f, 0.9f, 1.0f, 1.0f));
			}
			else if(str_startswith_nocase(pRest, "right") || str_startswith_nocase(pRest, "r"))
			{
				g_Config.m_ClArgonAiMode = 3;
				Notify("DDNet-AI Mode: RIGHT WB (Правое ВБ)", ColorRGBA(0.3f, 0.9f, 1.0f, 1.0f));
			}
			else if(str_startswith_nocase(pRest, "auto"))
			{
				g_Config.m_ClArgonAiMode = 4;
				Notify("DDNet-AI Mode: AUTO WB (Авто ВБ)", ColorRGBA(0.3f, 0.9f, 1.0f, 1.0f));
			}
			else if(str_startswith_nocase(pRest, "off") || str_startswith_nocase(pRest, "map") || str_startswith_nocase(pRest, "all"))
			{
				g_Config.m_ClArgonAiMode = 1;
				Notify("DDNet-AI Mode: FULL MAP FIGHT (Вся карта)", ColorRGBA(0.3f, 1.0f, 0.5f, 1.0f));
			}
			else
			{
				g_Config.m_ClArgonAiMode = 4;
				Notify("Usage: !wb left | right | auto | off (set to AUTO WB)", ColorRGBA(0.9f, 0.8f, 0.3f, 1.0f));
			}
			return true;
		}
	}

	if(str_comp_nocase(pCmd, "lwb") == 0)
	{
		g_Config.m_ClArgonAiMode = 2;
		Notify("DDNet-AI Mode: LEFT WB", ColorRGBA(0.3f, 0.9f, 1.0f, 1.0f));
		return true;
	}
	if(str_comp_nocase(pCmd, "rwb") == 0)
	{
		g_Config.m_ClArgonAiMode = 3;
		Notify("DDNet-AI Mode: RIGHT WB", ColorRGBA(0.3f, 0.9f, 1.0f, 1.0f));
		return true;
	}
	if(str_comp_nocase(pCmd, "roam") == 0 || str_comp_nocase(pCmd, "fullmap") == 0)
	{
		g_Config.m_ClArgonAiMode = 1;
		Notify("DDNet-AI Mode: FULL MAP FIGHT", ColorRGBA(0.3f, 1.0f, 0.5f, 1.0f));
		return true;
	}
	if(str_comp_nocase(pCmd, "guard") == 0 || str_comp_nocase(pCmd, "bodyguard") == 0)
	{
		g_Config.m_ClArgonAiMode = 0;
		Notify("DDNet-AI Mode: BODYGUARD", ColorRGBA(0.3f, 1.0f, 0.5f, 1.0f));
		return true;
	}
	if(const char *pRest = str_startswith_nocase(pCmd, "strong"))
	{
		while(*pRest == ' ')
			pRest++;
		if(str_startswith_nocase(pRest, "off") || *pRest == '0')
			g_Config.m_ClArgonAiStrong = 0;
		else if(str_startswith_nocase(pRest, "on") || *pRest == '1')
			g_Config.m_ClArgonAiStrong = 1;
		else
			g_Config.m_ClArgonAiStrong ^= 1;
		Notify(g_Config.m_ClArgonAiStrong ? "DDNet-AI Strong: ON (44x3 50Hz)" : "DDNet-AI Strong: OFF (Light)", ColorRGBA(0.4f, 1.0f, 0.4f, 1.0f));
		return true;
	}
	if(const char *pRest = str_startswith_nocase(pCmd, "setwb"))
	{
		while(*pRest == ' ')
			pRest++;
		int LocalCid = GameClient()->m_aLocalIds[g_Config.m_ClDummy];
		if(LocalCid >= 0 && LocalCid < MAX_CLIENTS && GameClient()->m_Snap.m_aCharacters[LocalCid].m_Active)
		{
			int Side = str_startswith_nocase(pRest, "r") ? 1 : -1;
			vec2 Pos = GameClient()->m_aClients[LocalCid].m_Predicted.m_Pos;
			for(int d = 0; d < NUM_DUMMIES; ++d)
				m_aAiPlanner[d].SetCustomWbSpot(Side, Pos);
			Notify(Side > 0 ? "Custom RIGHT WB spot saved!" : "Custom LEFT WB spot saved!", ColorRGBA(0.3f, 1.0f, 0.7f, 1.0f));
		}
		return true;
	}

	if(const char *pRest = str_startswith_nocase(pCmd, "unwar"))
	{
		while(*pRest == ' ')
			pRest++;
		RemoveWarPlayer(pRest);
		return true;
	}

	if(str_startswith_nocase(pCmd, "warlist") || str_startswith_nocase(pCmd, "war_list"))
	{
		PrintWarList();
		return true;
	}

	if(const char *pRest = str_startswith_nocase(pCmd, "war"))
	{
		while(*pRest == ' ')
			pRest++;
		AddWarPlayer(pRest);
		return true;
	}

	if(const char *pRest = str_startswith_nocase(pCmd, "unteam"))
	{
		while(*pRest == ' ')
			pRest++;
		RemoveTeamPlayer(pRest);
		return true;
	}

	if(const char *pRest = str_startswith_nocase(pCmd, "antiteam"))
	{
		while(*pRest == ' ')
			pRest++;
		RemoveTeamPlayer(pRest);
		return true;
	}

	if(const char *pRest = str_startswith_nocase(pCmd, "delteam"))
	{
		while(*pRest == ' ')
			pRest++;
		RemoveTeamPlayer(pRest);
		return true;
	}

	if(str_startswith_nocase(pCmd, "teamlist") || str_startswith_nocase(pCmd, "team_list"))
	{
		PrintTeamList();
		return true;
	}

	if(const char *pRest = str_startswith_nocase(pCmd, "team"))
	{
		while(*pRest == ' ')
			pRest++;
		// Pass through server DDRace commands like !team 1, !team lock, !team join
		if(*pRest == '\0' || str_isallnum(pRest) || str_comp_nocase(pRest, "lock") == 0 ||
			str_comp_nocase(pRest, "unlock") == 0 || str_comp_nocase(pRest, "invite") == 0 ||
			str_comp_nocase(pRest, "join") == 0 || str_comp_nocase(pRest, "leave") == 0)
		{
			return false;
		}
		AddTeamPlayer(pRest);
		return true;
	}

	if(str_startswith_nocase(pCmd, "blockinfo") || str_startswith_nocase(pCmd, "blocklearn"))
	{
		ConBlockLearningInfo(nullptr, this);
		return true;
	}

	if(str_startswith_nocase(pCmd, "clearblock"))
	{
		ConClearBlockLearning(nullptr, this);
		return true;
	}

	if(str_startswith_nocase(pCmd, "dangerinfo") || str_startswith_nocase(pCmd, "dangerlist") || str_startswith_nocase(pCmd, "mistakes"))
	{
		ConDangerInfo(nullptr, this);
		return true;
	}

	if(str_startswith_nocase(pCmd, "cleardanger") || str_startswith_nocase(pCmd, "clearmistakes"))
	{
		ConClearDangerZones(nullptr, this);
		return true;
	}

	if(str_startswith_nocase(pCmd, "prune") || str_startswith_nocase(pCmd, "cleanblock"))
	{
		ConPruneGarbage(nullptr, this);
		return true;
	}

	if(str_startswith_nocase(pCmd, "opponents") || str_startswith_nocase(pCmd, "profiles"))
	{
		ConOpponentProfiles(nullptr, this);
		return true;
	}

	if(str_startswith_nocase(pCmd, "clearopponents") || str_startswith_nocase(pCmd, "clearprofiles"))
	{
		ConClearOpponentProfiles(nullptr, this);
		return true;
	}

	if(str_startswith_nocase(pCmd, "lines") || str_startswith_nocase(pCmd, "visuals") || str_startswith_nocase(pCmd, "blocklines"))
	{
		ConBlockVisuals(nullptr, this);
		return true;
	}

	return false;
}

bool CArgon::CollisionIsValid() const
{
	return Collision() && Collision()->GetWidth() > 0 && Collision()->GetHeight() > 0;
}

bool CArgon::IsFreezeTile(int MapIndex) const
{
	if(!CollisionIsValid())
		return false;
	return ArgonAvoidFreeze::IsHazardTile(Collision(), GameClient()->m_PredictedWorld.Switchers(), 0, MapIndex);
}

bool CArgon::IsFreezeAt(vec2 Pos) const
{
	if(!CollisionIsValid())
		return false;
	return ArgonAvoidFreeze::IsHazardPos(Collision(), GameClient()->m_PredictedWorld.Switchers(), 0, Pos);
}

bool CArgon::CheckFreezePath(vec2 From, vec2 To) const
{
	if(!CollisionIsValid())
		return false;
	if(IsFreezeAt(To))
		return true;

	const int W = Collision()->GetWidth();
	const int H = Collision()->GetHeight();
	if(W <= 0 || H <= 0)
		return false;

	const float d = distance(From, To);
	if(d < 0.001f)
	{
		return IsFreezeAt(To);
	}

	// In DDNet physics, freeze triggers when the tee center position enters a freeze tile:
	// round_to_int(Pos.x) / 32 and round_to_int(Pos.y) / 32.
	// Since tee proximity radius is 14.0f and a map tile is 32x32, a tee can stand with up to
	// ~13.5px of its body inside the freeze tile (nearly half a tile: 13.5/32 ≈ 42%) without freezing.
	// We allow standing right up to the exact threshold, with a small 0.25f safety buffer along movement direction
	// so the player can walk freely onto half a tile of freeze without slipping in.
	vec2 StepDir = (To - From) / d;
	if(IsFreezeAt(To + StepDir * 0.25f))
		return true;

	const int Steps = (int)(d + 1.0f);
	int LastIndex = -1;
	for(int i = 0; i <= Steps; ++i)
	{
		float a = (float)i / d;
		vec2 Tmp = mix(From, To, a);
		if(IsFreezeAt(Tmp))
			return true;
		int Nx = std::clamp((int)Tmp.x / 32, 0, W - 1);
		int Ny = std::clamp((int)Tmp.y / 32, 0, H - 1);
		int Index = Ny * W + Nx;
		if(Index != LastIndex)
		{
			if(IsFreezeTile(Index))
				return true;
			LastIndex = Index;
		}
	}
	return false;
}

bool CArgon::GetPlayerFreezeState(int ClientId, int *pRemainingTicks, bool *pInsideFreezeTile) const
{
	if(pRemainingTicks)
		*pRemainingTicks = 0;
	if(pInsideFreezeTile)
		*pInsideFreezeTile = false;

	if(ClientId < 0 || ClientId >= MAX_CLIENTS || !GameClient()->m_Snap.m_aCharacters[ClientId].m_Active)
		return false;

	const CGameClient::CClientData &ClientData = GameClient()->m_aClients[ClientId];
	const CCharacterCore &Core = ClientData.m_Predicted;
	int LocalDummyIdx = -1;
	for(int d = 0; d < NUM_DUMMIES; ++d)
	{
		if(GameClient()->m_aLocalIds[d] == ClientId)
		{
			LocalDummyIdx = d;
			break;
		}
	}
	const bool UsePredTick = (LocalDummyIdx >= 0 && LocalDummyIdx == g_Config.m_ClDummy && GameClient()->Predict());
	const int64_t CurTick = UsePredTick ? Client()->PredGameTick(g_Config.m_ClDummy) : Client()->GameTick(g_Config.m_ClDummy);

	int FreezeEnd = UsePredTick ? Core.m_FreezeEnd : ClientData.m_FreezeEnd;
	if(FreezeEnd == 0 && !UsePredTick && Core.m_FreezeEnd != 0)
		FreezeEnd = Core.m_FreezeEnd;
	if(FreezeEnd == 0 && !UsePredTick && GameClient()->m_Snap.m_aCharacters[ClientId].m_HasExtendedData)
		FreezeEnd = GameClient()->m_Snap.m_aCharacters[ClientId].m_ExtendedData.m_FreezeEnd;

	bool InTile = IsFreezeAt(Core.m_Pos) || Core.m_IsInFreeze;
	bool DeepFrozen = ClientData.m_DeepFrozen || Core.m_DeepFrozen || (FreezeEnd == -1);
	bool LiveFrozen = ClientData.m_LiveFrozen || Core.m_LiveFrozen;

	int Remaining = 0;
	if(DeepFrozen || InTile)
	{
		Remaining = 999999;
	}
	else if(FreezeEnd > 0)
	{
		Remaining = std::max(0, (int)(FreezeEnd - CurTick));
	}
	else if(!GameClient()->m_Snap.m_aCharacters[ClientId].m_HasExtendedData && Core.m_FreezeStart > 0 && (CurTick >= Core.m_FreezeStart && CurTick - Core.m_FreezeStart < 150))
	{
		Remaining = std::max(0, 150 - (int)(CurTick - Core.m_FreezeStart));
	}

	bool IsFrozen = InTile || DeepFrozen || LiveFrozen || (Remaining > 0) || Core.m_IsInFreeze;

	if(pRemainingTicks)
		*pRemainingTicks = Remaining;
	if(pInsideFreezeTile)
		*pInsideFreezeTile = InTile;

	return IsFrozen;
}

int CArgon::GetFriendBlockingPlayer(int TargetCid, int Slot, int ClientId, int GuardClientId) const
{
	if(TargetCid < 0 || TargetCid >= MAX_CLIENTS)
		return -1;

	if(!GameClient()->m_Snap.m_aCharacters[TargetCid].m_Active)
		return -1;

	const CCharacterCore &TargetChar = GameClient()->m_aClients[TargetCid].m_Predicted;
	int LocalTeam = (GuardClientId >= 0 && GuardClientId < MAX_CLIENTS) ? GameClient()->m_Teams.Team(GuardClientId) : 0;

	for(int f = 0; f < MAX_CLIENTS; ++f)
	{
		if(f == ClientId || (GuardClientId >= 0 && f == GuardClientId) || f == TargetCid)
			continue;
		if(!GameClient()->m_Snap.m_aCharacters[f].m_Active)
			continue;
		if(GameClient()->m_aClients[f].m_Team == TEAM_SPECTATORS)
			continue;

		bool IsFriend = GameClient()->m_aClients[f].m_Friend ||
				(LocalTeam > 0 && GameClient()->m_Teams.SameTeam(GuardClientId, f));

		if(!IsFriend)
			continue;

		const CCharacterCore &FriendChar = GameClient()->m_aClients[f].m_Predicted;
		float DistFriendToTarget = distance(FriendChar.m_Pos, TargetChar.m_Pos);

		// Friend is blocking Target if:
		// 1) Friend is actively hooking the Target
		// 2) Target is actively hooking the Friend
		// 3) Friend and Target are locked in melee range (< 180px) in a duel
		if(FriendChar.HookedPlayer() == TargetCid || TargetChar.HookedPlayer() == f || DistFriendToTarget < 180.0f)
		{
			return f;
		}
	}
	return -1;
}

int CArgon::SimulatePathEx(
	const CCharacterCore &StartCore,
	int FirstDir, int FirstJump, int SecondJump, int FirstHook,
	int ContDir, int HoldFirstDirTicks,
	int MaxTicks,
	bool HasEnemyPuller,
	vec2 EnemyPullerPos,
	vec2 *pOutHitPos) const
{
	if(!CollisionIsValid())
		return -1;
	return ArgonAvoidFreeze::SimulatePathEx(
		const_cast<CCollision *>(Collision()),
		&GameClient()->m_Teams,
		GameClient()->m_PredictedWorld.Switchers(),
		StartCore,
		FirstDir, FirstJump, SecondJump, FirstHook,
		ContDir, HoldFirstDirTicks, MaxTicks,
		HasEnemyPuller, EnemyPullerPos,
		GameClient()->m_GameInfo.m_NoWeakHookAndBounce,
		pOutHitPos);
}

int CArgon::SimulatePath(
	const CCharacterCore &StartCore,
	int FirstDir, int FirstJump, int FirstHook,
	int ContDir, int ContJump,
	int MaxTicks) const
{
	return SimulatePathEx(StartCore, FirstDir, FirstJump, ContJump, FirstHook, ContDir, 1, MaxTicks, false, vec2(0.0f, 0.0f), nullptr);
}

bool CArgon::HazardWithinPx(vec2 Pos, int Direction, float DistancePx) const
{
	if(Direction == 0 || !CollisionIsValid())
		return false;

	for(float Ahead = 16.0f; Ahead <= DistancePx; Ahead += 20.0f)
	{
		float CheckX = Pos.x + Direction * Ahead;
		// If there is a solid wall directly in front at eye level, we won't walk off into a pit
		if(Collision()->CheckPoint(round_to_int(CheckX), round_to_int(Pos.y)))
			return false;

		// Scan downwards up to 5 tiles (~160px) for freeze or hazard drop-offs
		for(int dy = 0; dy <= 5; dy++)
		{
			vec2 DownCheck(CheckX, Pos.y + dy * 32.0f);
			if(IsFreezeAt(DownCheck))
				return true;
			if(Collision()->CheckPoint(round_to_int(DownCheck.x), round_to_int(DownCheck.y)))
				break; // Solid ground blocks the pit
		}
	}
	return false;
}

vec2 CArgon::PredictIntercept(vec2 Origin, vec2 TargetPos, vec2 TargetVel, float ProjectileSpeed) const
{
	float Speed = (ProjectileSpeed > 1.0f) ? ProjectileSpeed : 60.0f; // Default hook speed 60 px/tick (3000 px/sec)
	float Dist = distance(Origin, TargetPos);
	float Ticks = Dist / Speed;

	// First pass
	vec2 PredPos = TargetPos + TargetVel * Ticks;
	// Gravity compensation for airborne targets
	PredPos.y += 0.5f * 0.5f * Ticks * Ticks;

	// Second pass refinement
	Ticks = distance(Origin, PredPos) / Speed;
	PredPos = TargetPos + TargetVel * Ticks;
	PredPos.y += 0.5f * 0.5f * Ticks * Ticks;

	// Clamp prediction if target would collide with a solid wall
	vec2 HitWallPos;
	if(CollisionIsValid() && Collision()->IntersectLine(TargetPos, PredPos, nullptr, &HitWallPos))
	{
		PredPos = HitWallPos;
	}

	// Avoid shooting hook straight into an occluding wall corner if target itself is visible
	if(CollisionIsValid() && Collision()->IntersectLine(Origin, PredPos, nullptr, nullptr))
	{
		if(!Collision()->IntersectLine(Origin, TargetPos, nullptr, nullptr))
		{
			vec2 SafeLead = TargetPos;
			for(float f = 0.8f; f >= 0.15f; f -= 0.15f)
			{
				vec2 Cand = mix(TargetPos, PredPos, f);
				if(!Collision()->IntersectLine(Origin, Cand, nullptr, nullptr))
				{
					SafeLead = Cand;
					break;
				}
			}
			PredPos = SafeLead;
		}
	}

	return PredPos;
}

bool CArgon::TryFreezeWallMovement(const CCharacterCore &StartCore, CNetObj_PlayerInput &Input, vec2 DangerHitPos, int LookaheadTicks) const
{
	if(!CollisionIsValid())
		return false;
	return ArgonAvoidFreeze::TryFreezeWallMovement(
		const_cast<CCollision *>(Collision()),
		&GameClient()->m_Teams,
		GameClient()->m_PredictedWorld.Switchers(),
		StartCore,
		Input,
		DangerHitPos,
		LookaheadTicks,
		GameClient()->m_GameInfo.m_NoWeakHookAndBounce);
}

void CArgon::ApplyAvoidFreeze(
	const CCharacterCore &LocalChar,
	CNetObj_PlayerInput *pInput,
	bool CheckStartIgnore,
	int DummyIndex,
	bool InBlockCombat,
	bool HasEnemyPuller,
	vec2 EnemyPullerPos,
	bool *pOutUnavoidable)
{
	if(pOutUnavoidable)
		*pOutUnavoidable = false;
	if(!CollisionIsValid())
		return;

	SAvoidFreezeConfig Cfg;
	Cfg.m_LookaheadTicks = std::clamp(g_Config.m_ClArgonAvoidFreezeTicks, 12, 32);
	Cfg.m_AllowJump = !CheckStartIgnore || (g_Config.m_ClArgonAvoidFreezeJump != 0);
	Cfg.m_AllowHook = (g_Config.m_ClArgonAvoidFreezeHook != 0);
	Cfg.m_CheckStartIgnore = CheckStartIgnore;
	Cfg.m_StartIgnore = (g_Config.m_ClArgonAvoidFreezeStartIgnore != 0);
	Cfg.m_StartDist = std::clamp(g_Config.m_ClArgonAvoidFreezeStartDist, 1, 20);
	Cfg.m_InBlockCombat = InBlockCombat;
	Cfg.m_HasEnemyPuller = HasEnemyPuller;
	Cfg.m_EnemyPullerPos = EnemyPullerPos;
	Cfg.m_NoWeakHookAndBounce = GameClient()->m_GameInfo.m_NoWeakHookAndBounce;
	Cfg.m_PredTick = Client()->PredGameTick(DummyIndex);
	Cfg.m_LocalCid = GameClient()->m_aLocalIds[DummyIndex];

	const bool SelfUnfreezeActive = CheckStartIgnore &&
		(m_aSelfUnfreezeFiring[DummyIndex] > 0 || m_aSelfUnfreezeFiredThisTick[DummyIndex] || m_aSelfUnfreezing[DummyIndex]);

	ArgonAvoidFreeze::ApplyAvoidFreeze(
		Collision(),
		&GameClient()->m_Teams,
		GameClient()->m_PredictedWorld.Switchers(),
		LocalChar,
		pInput,
		Cfg,
		SelfUnfreezeActive,
		pOutUnavoidable);
}

void CArgon::HandleAvoidFreeze(CNetObj_PlayerInput *pInput, int DummyIndex)
{
	if(Client()->State() != IClient::STATE_ONLINE || !CollisionIsValid())
		return;

	int LocalCid = GameClient()->m_aLocalIds[DummyIndex];
	if(LocalCid < 0 || LocalCid >= MAX_CLIENTS || !GameClient()->m_Snap.m_aCharacters[LocalCid].m_Active || !GameClient()->m_Snap.m_pLocalCharacter)
	{
		m_aAvoidWasAlive[DummyIndex] = false;
		m_aRespawnTransit[DummyIndex] = true;
		return;
	}

	const CCharacterCore &LocalChar = GameClient()->m_aClients[LocalCid].m_Predicted;
	const int CurTick = Client()->GameTick(DummyIndex);

	// Initialize WB geometry once per map (never re-scans on non-WB maps!)
	if(!m_aAiPlanner[DummyIndex].IsMapLoadedFor(Collision()))
	{
		const char *pMap = Client()->ServerInfo().m_aMap;
		m_aAiPlanner[DummyIndex].OnMapLoad(Collision(), (pMap && pMap[0]) ? pMap : m_aCurrentMap);
	}

	const bool HasWb = m_aAiPlanner[DummyIndex].HasWb();
	const bool InTransit = HasWb && m_aAiPlanner[DummyIndex].IsInTransitZone(LocalChar.m_Pos);
	const bool InSpawnRoom = HasWb && m_aAiPlanner[DummyIndex].IsInAvoidBox(LocalChar.m_Pos);

	// Detect respawn or teleport back to spawn -> enable Spawn-to-WB transit bypass
	const bool JustRespawned = !m_aAvoidWasAlive[DummyIndex] ||
				   (distance(LocalChar.m_Pos, m_aAvoidLastPos[DummyIndex]) > 280.0f && (InTransit || !HasWb));
	if(JustRespawned || InSpawnRoom)
	{
		m_aRespawnTransit[DummyIndex] = true;
		m_aAvoidSpawnPos[DummyIndex] = LocalChar.m_Pos;
		m_aAvoidSpawnTick[DummyIndex] = CurTick;
	}
	m_aAvoidWasAlive[DummyIndex] = true;
	m_aAvoidLastPos[DummyIndex] = LocalChar.m_Pos;

	if(!g_Config.m_ClArgonAvoidFreeze && !m_aAvoidFreezeKeyHeld[DummyIndex])
		return;

	// Account for the reaction on our own tee even when the other end is
	// frozen, a friend or the dummy. Include the tick the hook first lands.
	const int PredTick = Client()->PredGameTick(DummyIndex);
	const bool PlayerHook = LocalChar.m_HookState == HOOK_GRABBED && LocalChar.HookedPlayer() >= 0;
	const bool Launch = pInput->m_Hook && (LocalChar.m_HookState == HOOK_IDLE || LocalChar.m_HookState == HOOK_FLYING);
	if((PlayerHook || Launch) && !LocalChar.m_IsInFreeze && !LocalChar.m_DeepFrozen &&
		LocalChar.m_FreezeEnd >= 0 && LocalChar.m_FreezeEnd <= PredTick &&
		m_aSelfUnfreezeFiring[DummyIndex] == 0 && !m_aSelfUnfreezeFiredThisTick[DummyIndex] &&
		!(m_aSelfUnfreezing[DummyIndex] && m_aFireCooldown[DummyIndex] == 0))
	{
		auto &World = GameClient()->m_PredictedWorld;
		CArgonHookAvoid Avoid(Collision(), &GameClient()->m_Teams, LocalCid, GameClient()->m_GameInfo.m_NoWeakHookAndBounce, PredTick);
		const vec2 Origin = LocalChar.m_HookState == HOOK_FLYING ? LocalChar.m_HookPos : LocalChar.m_Pos;
		const vec2 Aim = LocalChar.m_HookState == HOOK_FLYING ? LocalChar.m_HookDir : normalize(vec2(pInput->m_TargetX, pInput->m_TargetY));
		const vec2 End = Origin + Aim * LocalChar.m_Tuning.m_HookLength;
		// Preserve the predicted world's strong/weak order, including on legacy servers.
		for(CEntity *pEnt = World.FindFirst(CGameWorld::ENTTYPE_CHARACTER); pEnt; pEnt = pEnt->TypeNext())
		{
			const int Id = pEnt->GetId();
			if(Id < 0 || Id >= MAX_CLIENTS)
				continue;
			const CCharacterCore &Other = GameClient()->m_aClients[Id].m_Predicted;
			if(Id != LocalCid && Id != LocalChar.HookedPlayer() && Other.HookedPlayer() != LocalCid &&
				distance(Other.m_Pos, LocalChar.m_Pos) > 64.0f &&
				(!Launch || distance(Other.m_Pos, ClosestPointOnSegment(Origin, End, Other.m_Pos)) > 64.0f))
				continue;
			Avoid.Add(Other, Id);
		}
		if(Avoid.Adjust(*pInput, std::clamp(g_Config.m_ClArgonAvoidFreezeTicks, 12, 32),
			   g_Config.m_ClArgonAvoidFreezeJump != 0, World.Switchers()))
		{
			m_aRespawnTransit[DummyIndex] = false;
			return;
		}
	}

	if(m_aAiPlanner[DummyIndex].IsCrossingActive())
		return;

	// Detect active blocking / PvP combat (INCLUDING frozen enemies near us!) & enemy hook puller
	const int PartnerCid = Client()->DummyConnected() ? GameClient()->m_aLocalIds[!DummyIndex] : -1;
	const int LocalTeam = GameClient()->m_Teams.Team(LocalCid);
	bool InBlockCombat = false;
	bool HasEnemyPuller = false;
	vec2 EnemyPullerPos(0.0f, 0.0f);

	for(int i = 0; i < MAX_CLIENTS; ++i)
	{
		if(i == LocalCid || i == PartnerCid)
			continue;
		if(!GameClient()->m_Snap.m_aCharacters[i].m_Active)
			continue;
		if(GameClient()->m_aClients[i].m_Team == TEAM_SPECTATORS)
			continue;
		if(LocalTeam > 0 && GameClient()->m_Teams.SameTeam(LocalCid, i))
			continue;
		if(IsTeamPlayer(i))
			continue;
		if(!IsWarPlayer(i) && GameClient()->m_aClients[i].m_Friend)
			continue;

		const CCharacterCore &En = GameClient()->m_aClients[i].m_Predicted;
		if(En.m_Solo)
			continue;

		if(En.HookedPlayer() == LocalCid)
		{
			InBlockCombat = true;
			HasEnemyPuller = true;
			EnemyPullerPos = En.m_Pos;
		}
		if(LocalChar.HookedPlayer() == i)
		{
			InBlockCombat = true;
		}
		if(!InSpawnRoom && !En.m_DeepFrozen && distance(LocalChar.m_Pos, En.m_Pos) < 300.0f)
		{
			InBlockCombat = true;
		}
	}

	// End spawn-to-WB transit bypass permanently (until next respawn!) once in WB hall OR fighting outside spawn
	if(InBlockCombat)
	{
		m_aRespawnTransit[DummyIndex] = false;
	}
	else if(HasWb)
	{
		if(!InTransit)
			m_aRespawnTransit[DummyIndex] = false;
	}
	else
	{
		if(distance(LocalChar.m_Pos, m_aAvoidSpawnPos[DummyIndex]) > 260.0f ||
			(CurTick - m_aAvoidSpawnTick[DummyIndex]) > 150 ||
			CurTick < m_aAvoidSpawnTick[DummyIndex])
		{
			m_aRespawnTransit[DummyIndex] = false;
		}
	}

	// Bypass AvoidFreeze ONLY when auto tube-crossing is active/enabled during spawn->WB walk
	const bool TubeCrossingMode = (g_Config.m_ClArgonBlockTubeCross != 0) || m_aAiPlanner[DummyIndex].IsCrossingActive();
	if(TubeCrossingMode && m_aRespawnTransit[DummyIndex] && (!HasWb || InTransit))
		return;

	bool Unavoidable = false;
	ApplyAvoidFreeze(LocalChar, pInput, true, DummyIndex, InBlockCombat, HasEnemyPuller, EnemyPullerPos, &Unavoidable);

	// If AvoidFreeze could not find a 0-freeze escape and hit fallback, try Self Auto Unfreeze ricochet now on the fallback path
	if(Unavoidable && (g_Config.m_ClArgonAutoUnfreeze || m_aAutoUnfreezeKeyHeld[DummyIndex]) &&
		g_Config.m_ClArgonSelfAutoUnfreeze && !m_aSelfUnfreezeKeyHeld[DummyIndex] && !m_aNeedReleaseFire[DummyIndex])
	{
		bool HasLaser = LocalChar.m_aWeapons[WEAPON_LASER].m_Got;
		if(!HasLaser && GameClient()->m_Snap.m_aCharacters[LocalCid].m_Cur.m_Weapon == WEAPON_LASER)
			HasLaser = true;
		if(LocalChar.m_LaserHitDisabled)
			HasLaser = false;
		TrySelfAutoUnfreeze(LocalChar, pInput, DummyIndex, HasLaser);
	}
}

int CArgon::FreezeKindAt(vec2 Pos, int Team) const
{
	if(!CollisionIsValid())
		return LU_FREEZE_NONE;
	return ArgonAvoidFreeze::FreezeKindAt(Collision(), GameClient()->m_PredictedWorld.Switchers(), Pos, Team);
}

int CArgon::SweepFreezeKind(vec2 Prev, vec2 Cur, int Team) const
{
	if(!CollisionIsValid())
		return LU_FREEZE_NONE;
	return ArgonAvoidFreeze::SweepFreezeKind(Collision(), GameClient()->m_PredictedWorld.Switchers(), Prev, Cur, Team);
}

int CArgon::TraceLaserSegments(vec2 Start, vec2 Dir, const CTuningParams &Tune, int MaxSegs, vec2 *pFrom, vec2 *pTo) const
{
	if(!CollisionIsValid())
		return 0;
	return ArgonAvoidFreeze::TraceLaserSegments(const_cast<CCollision *>(Collision()), Start, Dir, Tune, MaxSegs, pFrom, pTo);
}

bool CArgon::LaserBlockedByTees(vec2 A, vec2 B, float MaxLen, int DummyId, int MainId) const
{
	const float R = 28.0f + 1.5f;
	for(int i = 0; i < MAX_CLIENTS; i++)
	{
		if(i == DummyId || i == MainId)
			continue;
		if(!GameClient()->m_Snap.m_aCharacters[i].m_Active)
			continue;
		if(!GameClient()->m_Teams.CanCollide(i, DummyId))
			continue;
		const vec2 P = GameClient()->m_aClients[i].m_Predicted.m_Pos;
		vec2 Hit;
		if(closest_point_on_line(A, B, P, Hit) && distance(P, Hit) < R && distance(A, Hit) < MaxLen)
			return true;
	}
	return false;
}

bool CArgon::FindRicochetAngle(
	vec2 StartPos,
	const std::vector<vec2> &vTrajectory,
	const std::vector<int> &vFreeze,
	int FreezeIdx,
	int BounceTick,
	float LaserReach,
	float LaserBounceCost,
	int MaxBounces,
	vec2 *pOutDir,
	vec2 *pOutWallHit,
	vec2 *pOutBounceEnd,
	vec2 *pOutTargetPos)
{
	if(!CollisionIsValid())
		return false;
	return ArgonAvoidFreeze::FindRicochetAngle(
		const_cast<CCollision *>(Collision()),
		StartPos, vTrajectory, vFreeze, FreezeIdx, BounceTick,
		LaserReach, LaserBounceCost, MaxBounces,
		pOutDir, pOutWallHit, pOutBounceEnd, pOutTargetPos);
}

void CArgon::HandleAutoUnfreeze(CNetObj_PlayerInput *pInput, int DummyIndex)
{
	m_aSelfUnfreezeFiredThisTick[DummyIndex] = false;

	// 0. Multi-tick firing persistence for self-unfreeze ricochet
	if(m_aSelfUnfreezeFiring[DummyIndex] > 0)
	{
		m_aSelfUnfreezeFiring[DummyIndex]--;
		pInput->m_TargetX = round_to_int(m_aSelfUnfreezeAim[DummyIndex].x * 200.0f);
		pInput->m_TargetY = round_to_int(m_aSelfUnfreezeAim[DummyIndex].y * 200.0f);
		pInput->m_WantedWeapon = WEAPON_LASER + 1;
		pInput->m_Fire = (pInput->m_Fire + 1) | 1;
		if(m_aSelfUnfreezeFiring[DummyIndex] == 0)
		{
			m_aNeedReleaseFire[DummyIndex] = true;
		}
		return;
	}

	// Release fire on next tick if we triggered a shot last tick
	if(m_aNeedReleaseFire[DummyIndex])
	{
		pInput->m_Fire = (pInput->m_Fire + 1) & ~1;
		m_aNeedReleaseFire[DummyIndex] = false;
	}

	// Restore previous weapon after laser unfreeze shot ONLY when confirmed unfrozen or on timeout
	if(m_aUnfreezingTeammate[DummyIndex])
	{
		int TargetCid = m_aUnfreezeTargetCid[DummyIndex];
		if(TargetCid < 0 || TargetCid >= MAX_CLIENTS)
			TargetCid = GameClient()->m_aLocalIds[!DummyIndex];

		bool TargetInFreeze = false;
		if(TargetCid >= 0 && TargetCid < MAX_CLIENTS && GameClient()->m_Snap.m_aCharacters[TargetCid].m_Active)
		{
			const CCharacterCore &TargetChar = GameClient()->m_aClients[TargetCid].m_Predicted;
			TargetInFreeze = (TargetChar.m_FreezeStart > 0 || TargetChar.m_IsInFreeze || TargetChar.m_FreezeEnd > 0 || IsFreezeAt(TargetChar.m_Pos));
		}
		if(!TargetInFreeze && m_aRestoreWeapon[DummyIndex] >= 0)
		{
			pInput->m_WantedWeapon = m_aRestoreWeapon[DummyIndex] + 1;
			GameClient()->m_Controls.m_aInputData[DummyIndex].m_WantedWeapon = m_aRestoreWeapon[DummyIndex] + 1;
			m_aRestoreWeapon[DummyIndex] = -1;
			m_aRestoreWeaponTimer[DummyIndex] = 0;
			m_aRestoreTimeout[DummyIndex] = 0;
			m_aUnfreezingTeammate[DummyIndex] = false;
			m_aUnfreezeTargetCid[DummyIndex] = -1;
		}
	}
	else if(m_aSelfUnfreezing[DummyIndex])
	{
		int LocalCid = GameClient()->m_aLocalIds[DummyIndex];
		if(LocalCid >= 0 && LocalCid < MAX_CLIENTS && GameClient()->m_Snap.m_aCharacters[LocalCid].m_Active)
		{
			const CCharacterCore &LocalChar = GameClient()->m_aClients[LocalCid].m_Predicted;
			bool LocalInFreeze = (LocalChar.m_FreezeStart > 0 || LocalChar.m_IsInFreeze || LocalChar.m_FreezeEnd > 0 || IsFreezeAt(LocalChar.m_Pos));
			// Wait until laser bounce window has passed (>= 14 ticks after firing: m_aRestoreTimeout <= 106)
			if(!LocalInFreeze && m_aRestoreTimeout[DummyIndex] <= 106 && m_aRestoreWeapon[DummyIndex] >= 0)
			{
				pInput->m_WantedWeapon = m_aRestoreWeapon[DummyIndex] + 1;
				GameClient()->m_Controls.m_aInputData[DummyIndex].m_WantedWeapon = m_aRestoreWeapon[DummyIndex] + 1;
				m_aRestoreWeapon[DummyIndex] = -1;
				m_aRestoreWeaponTimer[DummyIndex] = 0;
				m_aRestoreTimeout[DummyIndex] = 0;
				m_aSelfUnfreezing[DummyIndex] = false;
			}
		}
	}

	if(m_aRestoreTimeout[DummyIndex] > 0)
	{
		m_aRestoreTimeout[DummyIndex]--;
		if(m_aRestoreTimeout[DummyIndex] == 0 && m_aRestoreWeapon[DummyIndex] >= 0)
		{
			pInput->m_WantedWeapon = m_aRestoreWeapon[DummyIndex] + 1;
			GameClient()->m_Controls.m_aInputData[DummyIndex].m_WantedWeapon = m_aRestoreWeapon[DummyIndex] + 1;
			m_aRestoreWeapon[DummyIndex] = -1;
			m_aUnfreezingTeammate[DummyIndex] = false;
			m_aSelfUnfreezing[DummyIndex] = false;
		}
	}

	if(HandleMainAutoAled(pInput, DummyIndex))
		return;

	if(!g_Config.m_ClArgonAutoUnfreeze && !m_aAutoUnfreezeKeyHeld[DummyIndex])
		return;

	if(Client()->State() != IClient::STATE_ONLINE)
		return;

	if(!CollisionIsValid())
		return;

	if(m_aFireCooldown[DummyIndex] > 0)
	{
		m_aFireCooldown[DummyIndex]--;
	}

	int LocalCid = GameClient()->m_aLocalIds[DummyIndex];
	if(LocalCid < 0 || LocalCid >= MAX_CLIENTS)
		return;

	if(!GameClient()->m_Snap.m_aCharacters[LocalCid].m_Active || !GameClient()->m_Snap.m_pLocalCharacter)
		return;

	const CCharacterCore &LocalChar = GameClient()->m_aClients[LocalCid].m_Predicted;

	auto SavePrevWeapon = [&]() {
		if(m_aRestoreWeapon[DummyIndex] < 0)
		{
			int PrevW = LocalChar.m_ActiveWeapon;
			if(PrevW < 0 || PrevW >= NUM_WEAPONS)
				PrevW = GameClient()->m_Snap.m_aCharacters[LocalCid].m_Cur.m_Weapon;
			if(PrevW >= 0 && PrevW < NUM_WEAPONS && PrevW != WEAPON_LASER)
				m_aRestoreWeapon[DummyIndex] = PrevW;
			else if(GameClient()->m_Controls.m_aInputData[DummyIndex].m_WantedWeapon > 0 &&
				GameClient()->m_Controls.m_aInputData[DummyIndex].m_WantedWeapon != WEAPON_LASER + 1)
				m_aRestoreWeapon[DummyIndex] = GameClient()->m_Controls.m_aInputData[DummyIndex].m_WantedWeapon - 1;
			else
				m_aRestoreWeapon[DummyIndex] = WEAPON_HAMMER;
			m_aRestoreTimeout[DummyIndex] = 120;
		}
	};

	// Check if player has freeze gun (laser / rifle)
	bool HasLaser = LocalChar.m_aWeapons[WEAPON_LASER].m_Got;
	if(!HasLaser && GameClient()->m_Snap.m_aCharacters[LocalCid].m_Cur.m_Weapon == WEAPON_LASER)
		HasLaser = true;

	if(LocalChar.m_LaserHitDisabled)
		HasLaser = false;

	// 1. Partner and Friends Auto Unfreeze:
	// - Laser: unfreezes partner AND DDNet friends silently!
	// - Hammer: ONLY unfreezes partner (main/dummy), never hits friends!
	int PartnerCid = GameClient()->m_aLocalIds[!DummyIndex];
	int UnfreezeTargetCid = -1;
	bool TargetIsPartner = false;

	// Priority 1: Check Partner (Dummy/Main)
	if(g_Config.m_ClArgonAutoUnfreezeDummy && (DummyIndex != 0 || g_Config.m_ClArgonMainAssistDummy))
	{
		if(PartnerCid >= 0 && PartnerCid < MAX_CLIENTS && GameClient()->m_Snap.m_aCharacters[PartnerCid].m_Active)
		{
			const CCharacterCore &PartnerChar = GameClient()->m_aClients[PartnerCid].m_Predicted;
			bool PartnerInFreeze = (PartnerChar.m_FreezeStart > 0 || PartnerChar.m_IsInFreeze || PartnerChar.m_FreezeEnd > 0 || IsFreezeAt(PartnerChar.m_Pos));
			if(PartnerInFreeze && !PartnerChar.m_DeepFrozen && (LocalChar.m_FreezeStart == 0 && !LocalChar.m_IsInFreeze && !LocalChar.m_DeepFrozen))
			{
				if(HasLaser)
				{
					vec2 ColTile, ColHit;
					if(!Collision()->IntersectLineTeleWeapon(LocalChar.m_Pos, PartnerChar.m_Pos, &ColTile, &ColHit))
					{
						UnfreezeTargetCid = PartnerCid;
						TargetIsPartner = true;
					}
				}
				if(UnfreezeTargetCid == -1 && !LocalChar.m_HammerHitDisabled && distance(LocalChar.m_Pos, PartnerChar.m_Pos) < 65.0f)
				{
					UnfreezeTargetCid = PartnerCid;
					TargetIsPartner = true;
				}
			}
		}
	}

	// Priority 2: DDNet Friends (ONLY if player has Laser!)
	if(UnfreezeTargetCid == -1 && HasLaser && g_Config.m_ClArgonAutoUnfreezeFriends && (LocalChar.m_FreezeStart == 0 && !LocalChar.m_IsInFreeze && !LocalChar.m_DeepFrozen))
	{
		float ClosestFriendDist = 1e9f;
		for(int i = 0; i < MAX_CLIENTS; ++i)
		{
			if(i == LocalCid || i == PartnerCid)
				continue;
			if(!GameClient()->m_Snap.m_aCharacters[i].m_Active)
				continue;
			if(GameClient()->m_aClients[i].m_Team == TEAM_SPECTATORS)
				continue;
			if(!GameClient()->m_aClients[i].m_Friend)
				continue;

			const CCharacterCore &FriendChar = GameClient()->m_aClients[i].m_Predicted;
			bool FriendInFreeze = (FriendChar.m_FreezeStart > 0 || FriendChar.m_IsInFreeze || FriendChar.m_FreezeEnd > 0 || IsFreezeAt(FriendChar.m_Pos));
			if(FriendInFreeze && !FriendChar.m_DeepFrozen)
			{
				vec2 ColTile, ColHit;
				if(!Collision()->IntersectLineTeleWeapon(LocalChar.m_Pos, FriendChar.m_Pos, &ColTile, &ColHit))
				{
					float d = distance(LocalChar.m_Pos, FriendChar.m_Pos);
					if(d < ClosestFriendDist)
					{
						ClosestFriendDist = d;
						UnfreezeTargetCid = i;
						TargetIsPartner = false;
					}
				}
			}
		}
	}

	if(UnfreezeTargetCid >= 0 && m_aFireCooldown[DummyIndex] == 0)
	{
		const CCharacterCore &TargetChar = GameClient()->m_aClients[UnfreezeTargetCid].m_Predicted;
		vec2 Aim = normalize(TargetChar.m_Pos - LocalChar.m_Pos);

		if(HasLaser)
		{
			vec2 ColTile, ColHit;
			if(!Collision()->IntersectLineTeleWeapon(LocalChar.m_Pos, TargetChar.m_Pos, &ColTile, &ColHit))
			{
				// Silent aim: only modify network input, never move mouse cursor
				pInput->m_TargetX = round_to_int(Aim.x * 200.0f);
				pInput->m_TargetY = round_to_int(Aim.y * 200.0f);

				SavePrevWeapon();
				m_aUnfreezingTeammate[DummyIndex] = true;
				m_aUnfreezeTargetCid[DummyIndex] = UnfreezeTargetCid;
				m_aSelfUnfreezing[DummyIndex] = false;

				pInput->m_WantedWeapon = WEAPON_LASER + 1;
				pInput->m_Fire = (pInput->m_Fire + 1) | 1;
				m_aNeedReleaseFire[DummyIndex] = true;
				m_aFireCooldown[DummyIndex] = 20;
				return;
			}
		}

		// Hammer: strictly for partner only! Never hammer friends!
		if(TargetIsPartner && !LocalChar.m_HammerHitDisabled && distance(LocalChar.m_Pos, TargetChar.m_Pos) < 65.0f)
		{
			pInput->m_TargetX = round_to_int(Aim.x * 200.0f);
			pInput->m_TargetY = round_to_int(Aim.y * 200.0f);

			SavePrevWeapon();
			m_aUnfreezingTeammate[DummyIndex] = true;
			m_aUnfreezeTargetCid[DummyIndex] = UnfreezeTargetCid;
			m_aSelfUnfreezing[DummyIndex] = false;

			pInput->m_WantedWeapon = WEAPON_HAMMER + 1;
			pInput->m_Fire = (pInput->m_Fire + 1) | 1;
			m_aNeedReleaseFire[DummyIndex] = true;
			m_aFireCooldown[DummyIndex] = 20;
			return;
		}
	}

	// 2. Self Auto Unfreeze via Laser & Physics Ricochet (Jumps & Aleds)
	// When AvoidFreeze is enabled (and manual +argon_self_unfreeze key is NOT held), AvoidFreeze runs first
	// in HandleAvoidFreeze and calls TrySelfAutoUnfreeze if freeze is unavoidable.
	if((!g_Config.m_ClArgonAvoidFreeze && !m_aAvoidFreezeKeyHeld[DummyIndex]) || m_aSelfUnfreezeKeyHeld[DummyIndex])
	{
		TrySelfAutoUnfreeze(LocalChar, pInput, DummyIndex, HasLaser);
	}
	else if(!m_aSelfUnfreezeFiring[DummyIndex] && !m_aSelfUnfreezing[DummyIndex])
	{
		m_aSelfUnfreezing[DummyIndex] = false;
	}
}

void CArgon::TrySelfAutoUnfreeze(const CCharacterCore &LocalChar, CNetObj_PlayerInput *pInput, int DummyIndex, bool HasLaser)
{
	int LocalCid = GameClient()->m_aLocalIds[DummyIndex];
	if(LocalCid < 0 || LocalCid >= MAX_CLIENTS)
		return;

	auto SavePrevWeapon = [&]() {
		if(m_aRestoreWeapon[DummyIndex] < 0)
		{
			int PrevW = LocalChar.m_ActiveWeapon;
			if(PrevW < 0 || PrevW >= NUM_WEAPONS)
				PrevW = GameClient()->m_Snap.m_aCharacters[LocalCid].m_Cur.m_Weapon;
			if(PrevW >= 0 && PrevW < NUM_WEAPONS && PrevW != WEAPON_LASER)
				m_aRestoreWeapon[DummyIndex] = PrevW;
			else if(GameClient()->m_Controls.m_aInputData[DummyIndex].m_WantedWeapon > 0 &&
				GameClient()->m_Controls.m_aInputData[DummyIndex].m_WantedWeapon != WEAPON_LASER + 1)
				m_aRestoreWeapon[DummyIndex] = GameClient()->m_Controls.m_aInputData[DummyIndex].m_WantedWeapon - 1;
			else
				m_aRestoreWeapon[DummyIndex] = WEAPON_HAMMER;
			m_aRestoreTimeout[DummyIndex] = 120;
		}
	};

	if((!g_Config.m_ClArgonSelfAutoUnfreeze && !m_aSelfUnfreezeKeyHeld[DummyIndex]) || !HasLaser)
	{
		if(!m_aSelfUnfreezeFiring[DummyIndex])
			m_aSelfUnfreezing[DummyIndex] = false;
		return;
	}

	// Cannot fire weapon if already frozen
	const int SelfPredTick = Client()->PredGameTick(DummyIndex);
	if(LocalChar.m_FreezeStart > 0 || LocalChar.m_IsInFreeze || LocalChar.m_DeepFrozen ||
		LocalChar.m_FreezeEnd < 0 || LocalChar.m_FreezeEnd > SelfPredTick || IsFreezeAt(LocalChar.m_Pos))
	{
		if(!m_aSelfUnfreezeFiring[DummyIndex])
			m_aSelfUnfreezing[DummyIndex] = false;
		return;
	}

	// Don't activate self-unfreeze if player is standing still on safe ground
	if(length(LocalChar.m_Vel) < 0.2f && !pInput->m_Direction && !pInput->m_Jump && !pInput->m_Hook)
	{
		if(!m_aSelfUnfreezeFiring[DummyIndex])
			m_aSelfUnfreezing[DummyIndex] = false;
		return;
	}

	// Calculate laser parameters and timing
	const CTuningParams *pTuning = &LocalChar.m_Tuning;
	float BounceDelayMs = pTuning->m_LaserBounceDelay;
	float DelayTicksFloat = (50.0f * BounceDelayMs) / 1000.0f;
	int BounceTick = (int)std::floor(DelayTicksFloat) + 1;
	if(BounceTick < 1)
		BounceTick = 8;
	float LaserReach = pTuning->m_LaserReach;
	float LaserBounceCost = pTuning->m_LaserBounceCost;

	// Simulate physics trajectory using the exact CCharacterCore engine physics
	int PredTicks = std::clamp(g_Config.m_ClArgonAutoUnfreezePredTicks, BounceTick + 8, 48);
	std::vector<vec2> vTrajectory;
	std::vector<int> vFreeze;
	vTrajectory.reserve(PredTicks + 1);
	vFreeze.reserve(PredTicks + 1);

	vTrajectory.push_back(LocalChar.m_Pos);
	int Team = GameClient()->m_Teams.Team(LocalCid);
	vFreeze.push_back(FreezeKindAt(LocalChar.m_Pos, Team));

	CCharacterCore Sim = LocalChar;
	Sim.SetCoreWorld(nullptr, Collision(), nullptr);

	int FreezeTick = -1;
	int FirstHazardStep = -1;
	for(int t = 1; t <= PredTicks; ++t)
	{
		vec2 PrevPos = Sim.m_Pos;
		if(FreezeTick >= 0)
		{
			// Frozen tee loses all movement/jump/hook input and drops hook until unfrozen
			Sim.m_Input.m_Direction = 0;
			Sim.m_Input.m_Jump = 0;
			Sim.m_Input.m_Hook = 0;
			Sim.m_HookState = HOOK_IDLE;
			Sim.SetHookedPlayer(-1);
		}
		else
		{
			Sim.m_Input.m_Direction = pInput->m_Direction;
			Sim.m_Input.m_Jump = (t == 1) ? pInput->m_Jump : 0;
			Sim.m_Input.m_Hook = pInput->m_Hook;
		}
		if(Sim.m_Input.m_TargetX == 0 && Sim.m_Input.m_TargetY == 0)
			Sim.m_Input.m_TargetY = -1;

		Sim.Tick(true, false);
		Sim.Move();
		Sim.Quantize();
		vTrajectory.push_back(Sim.m_Pos);

		int Kind = SweepFreezeKind(PrevPos, Sim.m_Pos, Team);
		vFreeze.push_back(Kind);

		if(FirstHazardStep < 0 && Kind != LU_FREEZE_NONE)
		{
			FirstHazardStep = t;
		}
		// DDNet HandleTiles checks m_Pos from end of step t on tick t+1 (after m_Core.Tick runs on tick t+1),
		// so m_FreezeTime becomes active at step t+1 and drops input starting on step t+2.
		if(FreezeTick < 0 && FirstHazardStep >= 0 && t > FirstHazardStep)
		{
			FreezeTick = t;
		}
	}

	if(FreezeTick < 0)
	{
		if(!m_aSelfUnfreezeFiring[DummyIndex])
			m_aSelfUnfreezing[DummyIndex] = false;
		return; // No freeze danger predicted
	}

	// Freeze danger detected! Pre-switch to Laser early so server registers weapon before shot
	SavePrevWeapon();
	pInput->m_WantedWeapon = WEAPON_LASER + 1;
	GameClient()->m_Controls.m_aInputData[DummyIndex].m_WantedWeapon = WEAPON_LASER + 1;

	vec2 AimDir, WallHit, BounceEnd, TargetPos;
	int MaxBounces = std::clamp((int)pTuning->m_LaserBounceNum, 1, 4);
	bool CanRicochet = FindRicochetAngle(LocalChar.m_Pos, vTrajectory, vFreeze, FreezeTick, BounceTick, LaserReach, LaserBounceCost, MaxBounces, &AimDir, &WallHit, &BounceEnd, &TargetPos);

	if(!CanRicochet)
	{
		if(!m_aSelfUnfreezeFiring[DummyIndex])
			m_aSelfUnfreezing[DummyIndex] = false;
		return;
	}

	const int ActiveW = LocalChar.m_ActiveWeapon;
	const int CurW = GameClient()->m_Snap.m_aCharacters[LocalCid].m_Cur.m_Weapon;
	const bool LaserReady = (ActiveW == WEAPON_LASER || CurW == WEAPON_LASER);
	const int LaserDelayTicks = (int)std::ceil(pTuning->GetWeaponFireDelay(WEAPON_LASER) * 50.0f) + 1;
	const int ReloadTicks = std::max(BounceTick + 15, LaserDelayTicks);
	const int SnapAttackTick = GameClient()->m_Snap.m_aCharacters[LocalCid].m_Cur.m_AttackTick;
	const int PredTick = Client()->PredGameTick(DummyIndex);
	const bool ServerLaserReloading = (CurW == WEAPON_LASER) && (SnapAttackTick > 0) && (PredTick >= SnapAttackTick) &&
		((PredTick - SnapAttackTick) < LaserDelayTicks);

	// Only let SelfAutoUnfreeze suppress AvoidFreeze when the laser can actually fire in time!
	if(m_aFireCooldown[DummyIndex] > 0 || ServerLaserReloading || (!LaserReady && FreezeTick <= 1))
	{
		if(!m_aSelfUnfreezeFiring[DummyIndex])
			m_aSelfUnfreezing[DummyIndex] = false;
		return;
	}

	// We found a confirmed dead-center ricochet angle that will unfreeze our tee!
	m_aSelfUnfreezing[DummyIndex] = true;

	// Wait until Laser is confirmed in hand before pulling trigger to prevent swinging hammer!
	if(!LaserReady)
	{
		return;
	}

	// Fire laser ricochet!
	if(m_aFireCooldown[DummyIndex] == 0)
	{
		m_aSelfUnfreezeFiring[DummyIndex] = 0;
		m_aSelfUnfreezeFiredThisTick[DummyIndex] = true;
		m_aSelfUnfreezeAim[DummyIndex] = AimDir;

		pInput->m_TargetX = round_to_int(AimDir.x * 500.0f);
		pInput->m_TargetY = round_to_int(AimDir.y * 500.0f);
		pInput->m_WantedWeapon = WEAPON_LASER + 1;
		pInput->m_Fire = (pInput->m_Fire + 1) | 1;
		m_aNeedReleaseFire[DummyIndex] = true;

		m_aFireCooldown[DummyIndex] = ReloadTicks;
		m_aRestoreTimeout[DummyIndex] = 120;

		m_Visual.m_Active = true;
		m_Visual.m_Timeout = 30;
		m_Visual.m_RayStart = LocalChar.m_Pos;
		m_Visual.m_WallHit = WallHit;
		m_Visual.m_BounceEnd = BounceEnd;
		m_Visual.m_TargetPos = TargetPos;
		m_Visual.m_FreezePos = vTrajectory[FreezeTick];
		m_Visual.m_vTrajectory = vTrajectory;
	}
}

bool CArgon::HandleDummyAutoUnfreeze(CNetObj_PlayerInput *pDummyInput, int DummyIndex)
{
	// 0. Release fire on next tick if dummy fired last tick
	if(m_DummyNeedReleaseFire)
	{
		pDummyInput->m_Fire = (pDummyInput->m_Fire + 1) & ~1;
		m_DummyNeedReleaseFire = false;
		return true;
	}

	if(m_DummyFireCooldown > 0)
	{
		m_DummyFireCooldown--;
	}

	if(!g_Config.m_ClArgonAutoUnfreezeDummy && !m_DummyAssistKeyHeld && !m_DummyAssistHookKeyHeld && !m_DummyAssistMoveKeyHeld)
		return false;

	if(Client()->State() != IClient::STATE_ONLINE)
		return false;

	if(!CollisionIsValid())
		return false;

	if(!GameClient()->m_Snap.m_pLocalCharacter)
		return false;

	int TargetDummyIndex = !DummyIndex;
	int TargetCid = GameClient()->m_aLocalIds[TargetDummyIndex];
	int DummyCid = GameClient()->m_aLocalIds[DummyIndex];

	if(TargetCid < 0 || TargetCid >= MAX_CLIENTS || DummyCid < 0 || DummyCid >= MAX_CLIENTS)
		return false;

	if(!GameClient()->m_Snap.m_aCharacters[TargetCid].m_Active || !GameClient()->m_Snap.m_aCharacters[DummyCid].m_Active)
		return false;

	const CCharacterCore &TargetChar = GameClient()->m_aClients[TargetCid].m_Predicted;
	const CCharacterCore &DummyChar = GameClient()->m_aClients[DummyCid].m_Predicted;

	auto ResetDummyMove = [&]() {
		if(m_DummyAssistedMove)
		{
			pDummyInput->m_Direction = 0;
			pDummyInput->m_Jump = 0;
			pDummyInput->m_Hook = 0;
			m_DummyAssistedMove = false;
			ApplyAvoidFreeze(DummyChar, pDummyInput, false);
			return true;
		}
		return false;
	};

	// Check if target player is in freeze
	bool TargetInFreeze = (TargetChar.m_FreezeStart > 0 || TargetChar.m_IsInFreeze || TargetChar.m_FreezeEnd > 0 || IsFreezeAt(TargetChar.m_Pos));

	// If target player is safe and NOT frozen:
	if(!TargetInFreeze)
	{
		// Target is safely unfrozen! Restore previously saved weapon immediately
		if(m_DummyRestoreWeapon >= 0)
		{
			pDummyInput->m_WantedWeapon = m_DummyRestoreWeapon + 1;
			m_DummyRestoreWeapon = -1;
			m_DummyRestoreTimeout = 0;
			ResetDummyMove();
			return true;
		}
		if(ResetDummyMove())
			return true;
		return false;
	}

	// Safety timeout: if target could not be unfrozen after 120 ticks, restore previous weapon
	if(m_DummyRestoreTimeout > 0)
	{
		m_DummyRestoreTimeout--;
		if(m_DummyRestoreTimeout == 0 && m_DummyRestoreWeapon >= 0)
		{
			pDummyInput->m_WantedWeapon = m_DummyRestoreWeapon + 1;
			m_DummyRestoreWeapon = -1;
		}
	}

	if(TargetChar.m_DeepFrozen)
	{
		if(ResetDummyMove())
			return true;
		return false;
	}

	if(DummyChar.m_FreezeStart > 0 || DummyChar.m_IsInFreeze || DummyChar.m_FreezeEnd > 0 || DummyChar.m_DeepFrozen || IsFreezeAt(DummyChar.m_Pos))
	{
		if(ResetDummyMove())
			return true;
		return false;
	}

	bool DummyHasLaser = DummyChar.m_aWeapons[WEAPON_LASER].m_Got;
	if(!DummyHasLaser && GameClient()->m_Snap.m_aCharacters[DummyCid].m_Cur.m_Weapon == WEAPON_LASER)
		DummyHasLaser = true;

	if(DummyChar.m_LaserHitDisabled)
		DummyHasLaser = false;

	float Dist = distance(DummyChar.m_Pos, TargetChar.m_Pos);

	// 1. Laser unfreeze (Direct + Symona Multi-Bounce Ray Fan Ricochet)
	if(DummyHasLaser)
	{
		// Save previous weapon if not already saved and not laser
		if(m_DummyRestoreWeapon < 0)
		{
			int PrevW = DummyChar.m_ActiveWeapon;
			if(PrevW < 0 || PrevW >= NUM_WEAPONS)
				PrevW = GameClient()->m_Snap.m_aCharacters[DummyCid].m_Cur.m_Weapon;
			if(PrevW >= 0 && PrevW < NUM_WEAPONS && PrevW != WEAPON_LASER)
				m_DummyRestoreWeapon = PrevW;
			else
				m_DummyRestoreWeapon = WEAPON_HAMMER;
			m_DummyRestoreTimeout = 120;
		}

		pDummyInput->m_WantedWeapon = WEAPON_LASER + 1;

		const int DummyActiveW = DummyChar.m_ActiveWeapon;
		const int DummyCurW = GameClient()->m_Snap.m_aCharacters[DummyCid].m_Cur.m_Weapon;
		const bool DummyLaserReady = (DummyActiveW == WEAPON_LASER || DummyCurW == WEAPON_LASER);

		// Fast-Path: Direct line-of-sight shot to teammate
		vec2 ColTile, ColHit;
		int Hit = Collision()->IntersectLineTeleWeapon(DummyChar.m_Pos, TargetChar.m_Pos, &ColTile, &ColHit);
		if(!Hit)
		{
			vec2 Aim = normalize(TargetChar.m_Pos - DummyChar.m_Pos);
			pDummyInput->m_TargetX = round_to_int(Aim.x * 500.0f);
			pDummyInput->m_TargetY = round_to_int(Aim.y * 500.0f);

			if(DummyLaserReady && m_DummyFireCooldown == 0)
			{
				pDummyInput->m_Fire = (pDummyInput->m_Fire + 1) | 1;
				m_DummyNeedReleaseFire = true;
				m_DummyFireCooldown = 15;
			}

			ResetDummyMove();
			ApplyAvoidFreeze(DummyChar, pDummyInput, false);
			return true;
		}

		// Ricochet-Path: Symona 360-Ray Fan Multi-Bounce Search around corners & walls
		const CTuningParams &DummyTune = DummyChar.m_Tuning;
		const int Key = round_to_int((float)DummyTune.m_LaserReach) * 131 + round_to_int((float)DummyTune.m_LaserBounceCost) * 7 + std::min((int)DummyTune.m_LaserBounceNum, 64);
		const float FanStep = 2.0f * pi / (float)FAN_RES;
		const vec2 D0 = DummyChar.m_Pos;
		const int MaxSegs = std::clamp((int)DummyTune.m_LaserBounceNum + 1, 2, 4);

		if(!m_FanValid || m_FanKey != Key || distance(m_FanOrigin, D0) > 0.5f)
		{
			for(int i = 0; i < FAN_RES; ++i)
			{
				const float a = (float)i * FanStep;
				m_aFan[i].m_NumSegs = TraceLaserSegments(D0, vec2(std::cos(a), std::sin(a)), DummyTune, MaxSegs, m_aFan[i].m_aFrom, m_aFan[i].m_aTo);
			}
			m_FanValid = true;
			m_FanKey = Key;
			m_FanOrigin = D0;
		}

		SShot BestShot;
		int BestFanIdx = -1;

		for(int i = 0; i < FAN_RES; ++i)
		{
			for(int s = 1; s < m_aFan[i].m_NumSegs; ++s)
			{
				const vec2 From = m_aFan[i].m_aFrom[s];
				const vec2 To = m_aFan[i].m_aTo[s];
				vec2 HitPt;
				if(!closest_point_on_line(From, To, TargetChar.m_Pos, HitPt))
					continue;
				const float d = distance(TargetChar.m_Pos, HitPt);
				if(d >= 26.0f)
					continue;
				if(LaserBlockedByTees(From, To, distance(From, HitPt), DummyCid, TargetCid))
					continue;

				const float Margin = 28.0f - d;
				if(Margin < 3.0f)
					continue;

				SShot Cand;
				Cand.m_Ok = true;
				Cand.m_Bounces = s;
				Cand.m_Margin = Margin;
				const float a = (float)i * FanStep;
				Cand.m_Dir = vec2(std::cos(a), std::sin(a));

				if(!BestShot.m_Ok || Cand.m_Bounces < BestShot.m_Bounces || (Cand.m_Bounces == BestShot.m_Bounces && Cand.m_Margin > BestShot.m_Margin))
				{
					BestShot = Cand;
					BestFanIdx = i;
				}
			}
		}

		if(BestShot.m_Ok)
		{
			// Sub-degree micro-step refinement
			const float BaseAngle = (float)BestFanIdx * FanStep;
			for(int k = -7; k <= 7; ++k)
			{
				if(k == 0)
					continue;
				const float RefAng = BaseAngle + (float)k * (0.05f * pi / 180.0f);
				const vec2 RefDir(std::cos(RefAng), std::sin(RefAng));
				vec2 rFrom[MAX_LASER_SEGS], rTo[MAX_LASER_SEGS];
				int nSegs = TraceLaserSegments(D0, RefDir, DummyTune, MaxSegs, rFrom, rTo);
				for(int s = 1; s < nSegs; ++s)
				{
					vec2 HitPt;
					if(!closest_point_on_line(rFrom[s], rTo[s], TargetChar.m_Pos, HitPt))
						continue;
					const float d = distance(TargetChar.m_Pos, HitPt);
					if(d >= 26.0f)
						continue;
					if(LaserBlockedByTees(rFrom[s], rTo[s], distance(rFrom[s], HitPt), DummyCid, TargetCid))
						continue;
					const float Margin = 28.0f - d;
					if(Margin > BestShot.m_Margin)
					{
						BestShot.m_Margin = Margin;
						BestShot.m_Dir = RefDir;
					}
				}
			}

			int Tx = round_to_int(BestShot.m_Dir.x * 500.0f);
			int Ty = round_to_int(BestShot.m_Dir.y * 500.0f);
			pDummyInput->m_TargetX = Tx;
			pDummyInput->m_TargetY = Ty;

			if(DummyLaserReady && m_DummyFireCooldown == 0)
			{
				pDummyInput->m_Fire = (pDummyInput->m_Fire + 1) | 1;
				m_DummyNeedReleaseFire = true;
				m_DummyFireCooldown = 15;
			}

			ResetDummyMove();
			ApplyAvoidFreeze(DummyChar, pDummyInput, false);
			return true;
		}

		// Also check DDNet friends if laser is available!
		if(g_Config.m_ClArgonAutoUnfreezeFriends)
		{
			for(int i = 0; i < MAX_CLIENTS; ++i)
			{
				if(i == TargetCid || i == DummyCid)
					continue;
				if(!GameClient()->m_Snap.m_aCharacters[i].m_Active || GameClient()->m_aClients[i].m_Team == TEAM_SPECTATORS)
					continue;
				if(!GameClient()->m_aClients[i].m_Friend)
					continue;

				const CCharacterCore &FriendChar = GameClient()->m_aClients[i].m_Predicted;
				bool FriendInFreeze = (FriendChar.m_FreezeStart > 0 || FriendChar.m_IsInFreeze || FriendChar.m_FreezeEnd > 0 || IsFreezeAt(FriendChar.m_Pos));
				if(FriendInFreeze && !FriendChar.m_DeepFrozen)
				{
					if(!Collision()->IntersectLineTeleWeapon(DummyChar.m_Pos, FriendChar.m_Pos, &ColTile, &ColHit))
					{
						vec2 Aim = normalize(FriendChar.m_Pos - DummyChar.m_Pos);
						pDummyInput->m_TargetX = round_to_int(Aim.x * 500.0f);
						pDummyInput->m_TargetY = round_to_int(Aim.y * 500.0f);

						if(DummyLaserReady && m_DummyFireCooldown == 0)
						{
							pDummyInput->m_Fire = (pDummyInput->m_Fire + 1) | 1;
							m_DummyNeedReleaseFire = true;
							m_DummyFireCooldown = 15;
						}

						ResetDummyMove();
						ApplyAvoidFreeze(DummyChar, pDummyInput, false);
						return true;
					}
				}
			}
		}
	}

	// 2. Direct hammer hit if within hammer reach
	if(Dist < 65.0f && !DummyChar.m_HammerHitDisabled && m_DummyFireCooldown == 0)
	{
		vec2 Aim = normalize(TargetChar.m_Pos - DummyChar.m_Pos);
		pDummyInput->m_TargetX = round_to_int(Aim.x * 200.0f);
		pDummyInput->m_TargetY = round_to_int(Aim.y * 200.0f);
		pDummyInput->m_WantedWeapon = WEAPON_HAMMER + 1;
		pDummyInput->m_Fire = (pDummyInput->m_Fire + 1) | 1;
		m_DummyNeedReleaseFire = true;
		m_DummyFireCooldown = 15;

		ResetDummyMove();
		ApplyAvoidFreeze(DummyChar, pDummyInput, false);
		return true;
	}

	// 3. Dummy Hook Assist: Hook the player to reel them out of freeze or pull them to safety
	if((g_Config.m_ClArgonDummyAssistHook || m_DummyAssistHookKeyHeld) && Dist <= 380.0f)
	{
		vec2 ColTile, ColHit;
		int HookHit = Collision()->IntersectLine(DummyChar.m_Pos, TargetChar.m_Pos, &ColTile, &ColHit);
		bool AlreadyHooked = (DummyChar.HookedPlayer() == TargetCid);
		if(!HookHit || AlreadyHooked)
		{
			vec2 Aim = normalize(TargetChar.m_Pos - DummyChar.m_Pos);
			pDummyInput->m_TargetX = round_to_int(Aim.x * 200.0f);
			pDummyInput->m_TargetY = round_to_int(Aim.y * 200.0f);
			pDummyInput->m_Hook = 1;

			// Reel player out of freeze: dummy steps backward onto safe ground
			float Dx = TargetChar.m_Pos.x - DummyChar.m_Pos.x;
			int ReelDir = (Dx > 0.0f) ? -1 : 1;
			if(SimulatePath(DummyChar, ReelDir, 0, 0, ReelDir, 0, 16) == -1)
			{
				pDummyInput->m_Direction = ReelDir;
				m_DummyAssistedMove = true;
			}
			ApplyAvoidFreeze(DummyChar, pDummyInput, false);
			return true;
		}
	}

	// 4. Parallel Action Evaluation & Wall Hooking Movement Assist
	if((g_Config.m_ClArgonDummyAssistMove || m_DummyAssistMoveKeyHeld) && Dist <= 550.0f)
	{
		struct SCandidate
		{
			int m_Dir;
			int m_Jump;
			int m_Hook;
			vec2 m_HookPos;
			float m_Score;
		};

		SCandidate BestCand = {0, 0, 0, vec2(0, 0), -1e9f};

		float Dx = TargetChar.m_Pos.x - DummyChar.m_Pos.x;
		int WantedDir = (Dx > 8.0f) ? 1 : ((Dx < -8.0f) ? -1 : 0);

		// Basic parallel movement candidate branches
		std::vector<SCandidate> vBranches;
		vBranches.push_back({WantedDir, 0, 0, vec2(0, 0), 0.0f});
		vBranches.push_back({WantedDir, 1, 0, vec2(0, 0), 0.0f});
		vBranches.push_back({0, 0, 0, vec2(0, 0), 0.0f});
		vBranches.push_back({-WantedDir, 0, 0, vec2(0, 0), 0.0f});

		// Wall hook candidates: sample rays towards walls and ceiling in direction of target
		vec2 DirToTarget = normalize(TargetChar.m_Pos - DummyChar.m_Pos);
		float BaseAngle = std::atan2(DirToTarget.y, DirToTarget.x);
		for(float AngleDelta : {-1.2f, -0.8f, -0.4f, 0.0f, 0.4f, 0.8f, -1.57f})
		{
			float Angle = BaseAngle + AngleDelta;
			vec2 RayDir = vec2(std::cos(Angle), std::sin(Angle));
			if(RayDir.y > 0.35f)
				continue;

			vec2 ColTile, ColHit;
			if(Collision()->IntersectLine(DummyChar.m_Pos, DummyChar.m_Pos + RayDir * 370.0f, &ColTile, &ColHit))
			{
				if(!IsFreezeAt(ColHit))
				{
					vBranches.push_back({WantedDir, 0, 1, ColHit, 0.0f});
					vBranches.push_back({WantedDir, 1, 1, ColHit, 0.0f});
				}
			}
		}

		// Evaluate each candidate using CCharacterCore engine physics simulation
		for(auto &Cand : vBranches)
		{
			CWorldCore StepWorld;
			CCharacterCore Sim = DummyChar;
			Sim.m_Id = DummyCid;
			Sim.SetCoreWorld(&StepWorld, Collision(), &GameClient()->m_Teams);
			if(Cand.m_Hook)
			{
				Sim.m_HookState = HOOK_GRABBED;
				Sim.m_HookPos = Cand.m_HookPos;
				Sim.SetHookedPlayer(-1);
			}

			bool Danger = false;
			const int SimTicks = 16;
			for(int t = 0; t < SimTicks; ++t)
			{
				vec2 Prev = Sim.m_Pos;
				Sim.m_Input = {};
				Sim.m_Input.m_Direction = Cand.m_Dir;
				Sim.m_Input.m_Jump = (t == 0) ? Cand.m_Jump : 0;
				Sim.m_Input.m_Hook = Cand.m_Hook ? 1 : 0;
				Sim.m_Input.m_TargetY = -100;
				Sim.Tick(true, false);
				Sim.Move();
				Sim.Quantize();
				if(IsFreezeAt(Sim.m_Pos) || CheckFreezePath(Prev, Sim.m_Pos))
				{
					Danger = true;
					break;
				}
			}

			if(Danger)
			{
				Cand.m_Score = -1e9f;
				continue;
			}

			// Closer distance to target is scored higher
			float EndDist = distance(Sim.m_Pos, TargetChar.m_Pos);
			Cand.m_Score = 1000.0f - EndDist;

			// Bonus if line of sight is clear
			vec2 ColT, ColH;
			if(!Collision()->IntersectLineTeleWeapon(Sim.m_Pos, TargetChar.m_Pos, &ColT, &ColH))
				Cand.m_Score += 600.0f;

			// Bonus if landed on ground
			if(Collision()->IsOnGround(Sim.m_Pos, 28.0f))
				Cand.m_Score += 150.0f;

			if(Cand.m_Score > BestCand.m_Score)
				BestCand = Cand;
		}

		if(BestCand.m_Score > -1e8f)
		{
			pDummyInput->m_Direction = BestCand.m_Dir;
			pDummyInput->m_Jump = BestCand.m_Jump;
			pDummyInput->m_Hook = BestCand.m_Hook;

			if(BestCand.m_Hook)
			{
				vec2 Aim = normalize(BestCand.m_HookPos - DummyChar.m_Pos);
				pDummyInput->m_TargetX = round_to_int(Aim.x * 200.0f);
				pDummyInput->m_TargetY = round_to_int(Aim.y * 200.0f);
			}
			else
			{
				vec2 Aim = normalize(TargetChar.m_Pos - DummyChar.m_Pos);
				pDummyInput->m_TargetX = round_to_int(Aim.x * 200.0f);
				pDummyInput->m_TargetY = round_to_int(Aim.y * 200.0f);
			}

			m_DummyAssistedMove = true;
			ApplyAvoidFreeze(DummyChar, pDummyInput, false);
			return true;
		}
	}

	if(ResetDummyMove())
		return true;

	return false;
}

bool CArgon::HandleDummyEvasion(CNetObj_PlayerInput *pDummyInput, int DummyIndex)
{
	if(!g_Config.m_ClArgonDummyEvasion && !m_DummyEvasionKeyHeld)
		return false;

	if(Client()->State() != IClient::STATE_ONLINE)
		return false;

	if(!CollisionIsValid())
		return false;

	int DummyCid = GameClient()->m_aLocalIds[DummyIndex];
	int TargetCid = GameClient()->m_aLocalIds[!DummyIndex];

	if(DummyCid < 0 || DummyCid >= MAX_CLIENTS)
		return false;

	if(!GameClient()->m_Snap.m_aCharacters[DummyCid].m_Active)
		return false;

	const CCharacterCore &DummyChar = GameClient()->m_aClients[DummyCid].m_Predicted;

	// Dead or in freeze: cannot evade
	if(DummyChar.m_FreezeStart > 0 || DummyChar.m_IsInFreeze || DummyChar.m_DeepFrozen || IsFreezeAt(DummyChar.m_Pos))
		return false;

	// 1. Detect Blocker or Aggressive Player
	int BlockerCid = -1;
	float ClosestBlockerDist = 999999.0f;
	bool BeingHooked = false;

	for(int i = 0; i < MAX_CLIENTS; ++i)
	{
		if(i == DummyCid || i == TargetCid)
			continue;
		if(!GameClient()->m_Snap.m_aCharacters[i].m_Active)
			continue;

		const CCharacterCore &Other = GameClient()->m_aClients[i].m_Predicted;
		if(Other.HookedPlayer() == DummyCid && Other.m_HookState == HOOK_GRABBED)
		{
			BeingHooked = true;
			BlockerCid = i;
			break;
		}

		float d = distance(Other.m_Pos, DummyChar.m_Pos);
		if(d < 110.0f && d < ClosestBlockerDist)
		{
			ClosestBlockerDist = d;
			BlockerCid = i;
		}
	}

	// 2. Counter-Pull / Anti-Hook Defense: being dragged by an enemy!
	if(BeingHooked && BlockerCid >= 0)
	{
		const CCharacterCore &BlockerChar = GameClient()->m_aClients[BlockerCid].m_Predicted;
		vec2 PullVec = normalize(BlockerChar.m_Pos - DummyChar.m_Pos);

		// Anchor hook: find a solid wall in opposite direction or ceiling to cancel pull
		vec2 AnchorDir = -PullVec;
		if(AnchorDir.y > -0.3f)
			AnchorDir.y = -0.7f;
		AnchorDir = normalize(AnchorDir);

		vec2 BestAnchor(0, 0);
		bool FoundAnchor = false;
		for(float Offset : {0.0f, -0.4f, 0.4f, -0.8f, 0.8f, -1.2f, 1.2f})
		{
			vec2 Ray = rotate(AnchorDir, Offset);
			vec2 ColTile, ColHit;
			if(Collision()->IntersectLine(DummyChar.m_Pos, DummyChar.m_Pos + Ray * 370.0f, &ColTile, &ColHit))
			{
				if(!IsFreezeAt(ColHit))
				{
					BestAnchor = ColHit;
					FoundAnchor = true;
					break;
				}
			}
		}

		if(FoundAnchor)
		{
			vec2 Aim = normalize(BestAnchor - DummyChar.m_Pos);
			pDummyInput->m_TargetX = round_to_int(Aim.x * 200.0f);
			pDummyInput->m_TargetY = round_to_int(Aim.y * 200.0f);
			pDummyInput->m_Hook = 1;
		}

		// Counter-strafe
		int CounterDir = (PullVec.x > 0.0f) ? -1 : 1;
		if(!HazardWithinPx(DummyChar.m_Pos, CounterDir, 48.0f) && SimulatePath(DummyChar, CounterDir, 0, 0, CounterDir, 0, 16) == -1)
			pDummyInput->m_Direction = CounterDir;
		else
			pDummyInput->m_Direction = 0;

		// Defensive hammer knockback if enemy dragged dummy close
		float BlockerDist = distance(BlockerChar.m_Pos, DummyChar.m_Pos);
		if(BlockerDist < 75.0f && !DummyChar.m_HammerHitDisabled && m_DummyFireCooldown == 0)
		{
			vec2 Aim = normalize(BlockerChar.m_Pos - DummyChar.m_Pos);
			pDummyInput->m_TargetX = round_to_int(Aim.x * 200.0f);
			pDummyInput->m_TargetY = round_to_int(Aim.y * 200.0f);
			pDummyInput->m_WantedWeapon = WEAPON_HAMMER + 1;
			pDummyInput->m_Fire = (pDummyInput->m_Fire + 1) | 1;
			m_DummyNeedReleaseFire = true;
			m_DummyFireCooldown = 15;
		}

		ApplyAvoidFreeze(DummyChar, pDummyInput, false);
		return true;
	}

	// 3. Blocker Encroaching / Rushing Dummy
	if(BlockerCid >= 0 && ClosestBlockerDist < 95.0f)
	{
		const CCharacterCore &BlockerChar = GameClient()->m_aClients[BlockerCid].m_Predicted;
		float BlockerDist = distance(BlockerChar.m_Pos, DummyChar.m_Pos);

		// Hammer knockback
		if(BlockerDist < 70.0f && !DummyChar.m_HammerHitDisabled && m_DummyFireCooldown == 0)
		{
			vec2 Aim = normalize(BlockerChar.m_Pos - DummyChar.m_Pos);
			pDummyInput->m_TargetX = round_to_int(Aim.x * 200.0f);
			pDummyInput->m_TargetY = round_to_int(Aim.y * 200.0f);
			pDummyInput->m_WantedWeapon = WEAPON_HAMMER + 1;
			pDummyInput->m_Fire = (pDummyInput->m_Fire + 1) | 1;
			m_DummyNeedReleaseFire = true;
			m_DummyFireCooldown = 15;
			ApplyAvoidFreeze(DummyChar, pDummyInput, false);
			return true;
		}

		// Juke / Vault over charging enemy
		float Dx = BlockerChar.m_Pos.x - DummyChar.m_Pos.x;
		bool HasHeadroom = !Collision()->CheckPoint(DummyChar.m_Pos.x, DummyChar.m_Pos.y - 36.0f);
		if(HasHeadroom && BlockerDist < 60.0f)
		{
			pDummyInput->m_Jump = 1;
			int VaultDir = (Dx > 0.0f) ? 1 : -1;
			if(!HazardWithinPx(DummyChar.m_Pos, VaultDir, 48.0f))
				pDummyInput->m_Direction = VaultDir;
		}
		else
		{
			int EvadeDir = (Dx > 0.0f) ? -1 : 1;
			if(!HazardWithinPx(DummyChar.m_Pos, EvadeDir, 48.0f) && SimulatePath(DummyChar, EvadeDir, 0, 0, EvadeDir, 0, 16) == -1)
				pDummyInput->m_Direction = EvadeDir;
		}
		ApplyAvoidFreeze(DummyChar, pDummyInput, false);
		return true;
	}

	// 4. Edge & 1-Tile Ledge Balancing
	bool Grounded = Collision()->IsOnGround(DummyChar.m_Pos, 28.0f);
	if(Grounded)
	{
		vec2 PosL = DummyChar.m_Pos + vec2(-16.0f, 20.0f);
		vec2 PosR = DummyChar.m_Pos + vec2(16.0f, 20.0f);
		bool LeftSolid = Collision()->CheckPoint(PosL.x, PosL.y);
		bool RightSolid = Collision()->CheckPoint(PosR.x, PosR.y);
		bool LeftFreeze = IsFreezeAt(PosL) || IsFreezeAt(DummyChar.m_Pos + vec2(-24.0f, 0.0f));
		bool RightFreeze = IsFreezeAt(PosR) || IsFreezeAt(DummyChar.m_Pos + vec2(24.0f, 0.0f));

		bool LeftUnsafe = (!LeftSolid || LeftFreeze);
		bool RightUnsafe = (!RightSolid || RightFreeze);

		if(LeftUnsafe && RightUnsafe)
		{
			// 1-tile block balance! Micro-align to center of tile
			float TileCenterX = std::floor(DummyChar.m_Pos.x / 32.0f) * 32.0f + 16.0f;
			float Diff = TileCenterX - DummyChar.m_Pos.x;
			if(Diff > 1.5f)
				pDummyInput->m_Direction = 1;
			else if(Diff < -1.5f)
				pDummyInput->m_Direction = -1;
			else
				pDummyInput->m_Direction = 0;
			pDummyInput->m_Jump = 0;
			ApplyAvoidFreeze(DummyChar, pDummyInput, false);
			return true;
		}
		else if(LeftUnsafe)
		{
			// Left edge unsafe: balance towards right
			if(DummyChar.m_Vel.x < -0.1f || pDummyInput->m_Direction < 0)
				pDummyInput->m_Direction = 1;
			pDummyInput->m_Jump = 0;
			ApplyAvoidFreeze(DummyChar, pDummyInput, false);
			return true;
		}
		else if(RightUnsafe)
		{
			// Right edge unsafe: balance towards left
			if(DummyChar.m_Vel.x > 0.1f || pDummyInput->m_Direction > 0)
				pDummyInput->m_Direction = -1;
			pDummyInput->m_Jump = 0;
			ApplyAvoidFreeze(DummyChar, pDummyInput, false);
			return true;
		}
	}

	return false;
}

namespace
{
	bool ApplyCoopAledPlan(
		const ArgonAvoidFreeze::SCoopAledPlan &Plan,
		CNetObj_PlayerInput *pInput,
		int *pCooldown,
		bool *pNeedRelease)
	{
		switch(Plan.m_Action)
		{
		case ArgonAvoidFreeze::COOP_ALED_HAMMER_NOW:
			pInput->m_WantedWeapon = WEAPON_HAMMER + 1;
			pInput->m_TargetX = Plan.m_TargetX;
			pInput->m_TargetY = Plan.m_TargetY;
			pInput->m_Fire = (pInput->m_Fire + ((pInput->m_Fire & 1) ? 2 : 1)) & INPUT_STATE_MASK;
			if(pCooldown)
				*pCooldown = 10;
			if(pNeedRelease)
				*pNeedRelease = true;
			return true;
		case ArgonAvoidFreeze::COOP_ALED_REPOSITION_FOR_HAMMER:
			pInput->m_Direction = Plan.m_Direction;
			if(Plan.m_Jump)
				pInput->m_Jump = 1;
			return true;
		case ArgonAvoidFreeze::COOP_ALED_HOOK_RESCUE:
			pInput->m_TargetX = Plan.m_TargetX;
			pInput->m_TargetY = Plan.m_TargetY;
			pInput->m_Hook = Plan.m_Hook;
			pInput->m_Direction = Plan.m_Direction;
			if(Plan.m_Jump)
				pInput->m_Jump = 1;
			return true;
		default:
			return false;
		}
	}
}

bool CArgon::HandleMainAutoAled(CNetObj_PlayerInput *pInput, int DummyIndex)
{
	if(m_aAutoAledNeedRelease[DummyIndex])
	{
		pInput->m_Fire = (pInput->m_Fire + 1) & ~1;
		m_aAutoAledNeedRelease[DummyIndex] = false;
	}

	if(m_aAutoAledCooldown[DummyIndex] > 0)
		m_aAutoAledCooldown[DummyIndex]--;

	if(!g_Config.m_ClArgonAutoAled && !m_aAutoAledKeyHeld[DummyIndex])
		return false;

	if(Client()->State() != IClient::STATE_ONLINE || !CollisionIsValid())
		return false;

	int LocalCid = GameClient()->m_aLocalIds[DummyIndex];
	int PartnerCid = GameClient()->m_aLocalIds[!DummyIndex];

	if(LocalCid < 0 || LocalCid >= MAX_CLIENTS || PartnerCid < 0 || PartnerCid >= MAX_CLIENTS)
		return false;

	if(!GameClient()->m_Snap.m_aCharacters[LocalCid].m_Active || !GameClient()->m_Snap.m_aCharacters[PartnerCid].m_Active)
		return false;

	const CCharacterCore &LocalChar = GameClient()->m_aClients[LocalCid].m_Predicted;
	const CCharacterCore &PartnerChar = GameClient()->m_aClients[PartnerCid].m_Predicted;

	if(LocalChar.m_FreezeStart > 0 || LocalChar.m_IsInFreeze || LocalChar.m_DeepFrozen || IsFreezeAt(LocalChar.m_Pos))
		return false;

	const float Dist = distance(LocalChar.m_Pos, PartnerChar.m_Pos);
	if(Dist > 380.0f || PartnerChar.m_DeepFrozen)
		return false;

	const bool PartnerInFreeze = (PartnerChar.m_FreezeStart > 0 || PartnerChar.m_IsInFreeze || IsFreezeAt(PartnerChar.m_Pos));
	const bool AllowHookRescue = (DummyIndex == 1 || m_aAutoAledKeyHeld[DummyIndex]);
	if(!AllowHookRescue && Dist > 120.0f)
		return false;

	ArgonAvoidFreeze::SCoopAledPlan Plan;
	if(!ArgonAvoidFreeze::PlanCoopAledRescue(
		   Collision(),
		   &GameClient()->m_Teams,
		   GameClient()->m_PredictedWorld.Switchers(),
		   LocalChar,
		   PartnerChar,
		   PartnerInFreeze,
		   m_aAutoAledKeyHeld[DummyIndex],
		   AllowHookRescue,
		   m_aAutoAledCooldown[DummyIndex],
		   g_Config.m_SvNoWeakHook != 0,
		   &Plan))
	{
		return false;
	}

	if(!ApplyCoopAledPlan(Plan, pInput, &m_aAutoAledCooldown[DummyIndex], &m_aAutoAledNeedRelease[DummyIndex]))
		return false;
	if(Plan.m_Action == ArgonAvoidFreeze::COOP_ALED_HAMMER_NOW)
		GameClient()->m_Controls.m_aInputData[DummyIndex].m_WantedWeapon = WEAPON_HAMMER + 1;
	return true;
}

bool CArgon::HandleDummyAutoAled(CNetObj_PlayerInput *pDummyInput, int DummyIndex)
{
	if(m_DummyAutoAledNeedRelease)
	{
		pDummyInput->m_Fire = (pDummyInput->m_Fire + 1) & ~1;
		m_DummyAutoAledNeedRelease = false;
	}

	if(m_DummyAutoAledCooldown > 0)
		m_DummyAutoAledCooldown--;

	if(!g_Config.m_ClArgonAutoAled && !m_aAutoAledKeyHeld[DummyIndex])
		return false;

	if(Client()->State() != IClient::STATE_ONLINE || !CollisionIsValid())
		return false;

	int DummyCid = GameClient()->m_aLocalIds[DummyIndex];
	int MainCid = GameClient()->m_aLocalIds[!DummyIndex];

	if(DummyCid < 0 || DummyCid >= MAX_CLIENTS || MainCid < 0 || MainCid >= MAX_CLIENTS)
		return false;

	if(!GameClient()->m_Snap.m_aCharacters[DummyCid].m_Active || !GameClient()->m_Snap.m_aCharacters[MainCid].m_Active)
		return false;

	const CCharacterCore &DummyChar = GameClient()->m_aClients[DummyCid].m_Predicted;
	const CCharacterCore &MainChar = GameClient()->m_aClients[MainCid].m_Predicted;

	if(DummyChar.m_FreezeStart > 0 || DummyChar.m_IsInFreeze || DummyChar.m_DeepFrozen || IsFreezeAt(DummyChar.m_Pos))
		return false;

	if(MainChar.m_DeepFrozen)
		return false;

	const float Dist = distance(DummyChar.m_Pos, MainChar.m_Pos);
	if(Dist > 380.0f)
		return false;

	const bool MainInFreeze = (MainChar.m_FreezeStart > 0 || MainChar.m_IsInFreeze || IsFreezeAt(MainChar.m_Pos));
	ArgonAvoidFreeze::SCoopAledPlan Plan;
	if(!ArgonAvoidFreeze::PlanCoopAledRescue(
		   Collision(),
		   &GameClient()->m_Teams,
		   GameClient()->m_PredictedWorld.Switchers(),
		   DummyChar,
		   MainChar,
		   MainInFreeze,
		   m_aAutoAledKeyHeld[DummyIndex],
		   true,
		   m_DummyAutoAledCooldown,
		   g_Config.m_SvNoWeakHook != 0,
		   &Plan))
	{
		return false;
	}

	if(!ApplyCoopAledPlan(Plan, pDummyInput, &m_DummyAutoAledCooldown, &m_DummyAutoAledNeedRelease))
		return false;
	ApplyAvoidFreeze(DummyChar, pDummyInput, false);
	return true;
}

void CArgon::HandleRocketSave(CNetObj_PlayerInput *pInput, int DummyIndex)
{
	// 0. Release fire on next tick if triggered last tick
	if(m_aRocketSaveNeedRelease[DummyIndex])
	{
		pInput->m_Fire = (pInput->m_Fire + 1) & ~1;
		m_aRocketSaveNeedRelease[DummyIndex] = false;
	}

	if(m_aRocketSaveCooldown[DummyIndex] > 0)
		m_aRocketSaveCooldown[DummyIndex]--;

	if(Client()->State() != IClient::STATE_ONLINE)
		return;

	if(!CollisionIsValid())
		return;

	if(!GameClient()->m_Snap.m_pLocalCharacter)
		return;

	int LocalCid = GameClient()->m_aLocalIds[DummyIndex];
	if(LocalCid < 0 || LocalCid >= MAX_CLIENTS)
		return;

	if(!GameClient()->m_Snap.m_aCharacters[LocalCid].m_Active)
		return;

	const CCharacterCore &LocalChar = GameClient()->m_aClients[LocalCid].m_Predicted;

	// Cannot shoot if already frozen
	if(LocalChar.m_FreezeStart > 0 || LocalChar.m_IsInFreeze || LocalChar.m_DeepFrozen || IsFreezeAt(LocalChar.m_Pos))
		return;

	// Do not interfere if self-unfreeze ricochet is active or firing
	if(m_aSelfUnfreezing[DummyIndex] || m_aSelfUnfreezeFiring[DummyIndex] > 0)
		return;

	// Check if player has grenade launcher
	bool HasGrenade = LocalChar.m_aWeapons[WEAPON_GRENADE].m_Got ||
			  (GameClient()->m_Snap.m_aCharacters[LocalCid].m_Cur.m_Weapon == WEAPON_GRENADE);
	if(!HasGrenade || LocalChar.m_GrenadeHitDisabled)
		return;

	bool ManualTrigger = m_aRocketSaveKeyHeld[DummyIndex] || m_aRocketSaveOneShot[DummyIndex];
	m_aRocketSaveOneShot[DummyIndex] = false;

	bool AutoTrigger = false;
	if(g_Config.m_ClArgonRocketSave && !ManualTrigger)
	{
		// Auto detect danger: falling fast downwards or trajectory heading into freeze within 12 ticks
		bool InAir = !Collision()->IsOnGround(LocalChar.m_Pos, 28.0f);
		int FreezeDanger = SimulatePath(LocalChar, pInput->m_Direction, pInput->m_Jump, pInput->m_Hook, pInput->m_Direction, 0, 12);
		if(FreezeDanger != -1 || (InAir && LocalChar.m_Vel.y > 6.0f))
		{
			AutoTrigger = true;
		}
	}

	if(!ManualTrigger && !AutoTrigger)
		return;

	if(m_aRocketSaveCooldown[DummyIndex] > 0)
		return;

	// Search candidate angles beneath and beside the player to find the best blast point
	vec2 BestDir(0.0f, 1.0f);
	vec2 BestColPos = LocalChar.m_Pos + vec2(0.0f, 32.0f);
	float BestScore = -1e9f;
	bool Found = false;

	// Test directions in lower hemisphere (from bottom-left to bottom-right)
	for(int i = 0; i < 15; ++i)
	{
		float Angle = pi * 0.15f + (pi * 0.70f) * ((float)i / 14.0f);
		vec2 Dir(std::cos(Angle), std::sin(Angle)); // y is positive (downwards)

		vec2 ColTile, ColPos;
		int Hit = Collision()->IntersectLine(LocalChar.m_Pos, LocalChar.m_Pos + Dir * 140.0f, &ColTile, &ColPos);
		if(Hit)
		{
			float Dist = distance(LocalChar.m_Pos, ColPos);
			if(Dist >= 12.0f && Dist <= 135.0f)
			{
				vec2 Diff = LocalChar.m_Pos - ColPos;
				vec2 ForceDir = normalize(Diff);

				// Only consider explosion points that propel player upwards (ForceDir.y < -0.15f)
				if(ForceDir.y < -0.15f)
				{
					float Falloff = 1.0f - std::clamp((Dist - 48.0f) / (135.0f - 48.0f), 0.0f, 1.0f);
					float Score = -ForceDir.y * (0.6f + 0.4f * Falloff);

					// Bonus for boosting in current user direction
					if(pInput->m_Direction != 0 && ForceDir.x * (float)pInput->m_Direction > 0.0f)
						Score += 0.3f;

					if(!IsFreezeAt(ColPos))
						Score += 0.2f;

					if(Score > BestScore)
					{
						BestScore = Score;
						BestDir = Dir;
						BestColPos = ColPos;
						Found = true;
					}
				}
			}
		}
	}

	if(Found || ManualTrigger)
	{
		if(!Found)
		{
			BestDir = vec2(0.0f, 1.0f); // Default to straight down
			BestColPos = LocalChar.m_Pos + vec2(0.0f, 32.0f);
		}

		pInput->m_TargetX = round_to_int(BestDir.x * 200.0f);
		pInput->m_TargetY = round_to_int(BestDir.y * 200.0f);
		pInput->m_WantedWeapon = WEAPON_GRENADE + 1;
		pInput->m_Fire = (pInput->m_Fire + 1) | 1;
		m_aRocketSaveNeedRelease[DummyIndex] = true;
		pInput->m_Jump = 1; // Rocket jump combo
		m_aRocketSaveCooldown[DummyIndex] = 16;

		if(g_Config.m_ClArgonAutoUnfreezeVisual)
		{
			m_Visual.m_Active = true;
			m_Visual.m_Timeout = 25;
			m_Visual.m_RayStart = LocalChar.m_Pos;
			m_Visual.m_WallHit = BestColPos;
			m_Visual.m_BounceEnd = BestColPos;
			m_Visual.m_TargetPos = LocalChar.m_Pos;
		}
	}
}

bool CArgon::HandleDummyRocketSave(CNetObj_PlayerInput *pDummyInput, int DummyIndex)
{
	if(m_DummyRocketSaveNeedRelease)
	{
		pDummyInput->m_Fire = (pDummyInput->m_Fire + 1) & ~1;
		m_DummyRocketSaveNeedRelease = false;
		return true;
	}

	if(m_DummyRocketSaveCooldown > 0)
		m_DummyRocketSaveCooldown--;

	if(Client()->State() != IClient::STATE_ONLINE)
		return false;

	if(!CollisionIsValid())
		return false;

	if(!GameClient()->m_Snap.m_pLocalCharacter)
		return false;

	int TargetDummyIndex = !DummyIndex;
	int TargetCid = GameClient()->m_aLocalIds[TargetDummyIndex];
	int DummyCid = GameClient()->m_aLocalIds[DummyIndex];

	if(TargetCid < 0 || TargetCid >= MAX_CLIENTS || DummyCid < 0 || DummyCid >= MAX_CLIENTS)
		return false;

	if(!GameClient()->m_Snap.m_aCharacters[TargetCid].m_Active || !GameClient()->m_Snap.m_aCharacters[DummyCid].m_Active)
		return false;

	const CCharacterCore &TargetChar = GameClient()->m_aClients[TargetCid].m_Predicted;
	const CCharacterCore &DummyChar = GameClient()->m_aClients[DummyCid].m_Predicted;

	// Dummy cannot shoot if frozen
	if(DummyChar.m_FreezeStart > 0 || DummyChar.m_IsInFreeze || DummyChar.m_FreezeEnd > 0 || DummyChar.m_DeepFrozen || IsFreezeAt(DummyChar.m_Pos))
		return false;

	bool DummyHasGrenade = DummyChar.m_aWeapons[WEAPON_GRENADE].m_Got ||
			       (GameClient()->m_Snap.m_aCharacters[DummyCid].m_Cur.m_Weapon == WEAPON_GRENADE);
	if(!DummyHasGrenade || DummyChar.m_GrenadeHitDisabled)
		return false;

	bool ManualTrigger = m_DummyRocketSaveKeyHeld || m_DummyRocketSaveOneShot;
	m_DummyRocketSaveOneShot = false;

	bool AutoTrigger = false;
	if(g_Config.m_ClArgonRocketSaveDummy && !ManualTrigger)
	{
		bool TargetInDanger = (TargetChar.m_FreezeStart > 0 || TargetChar.m_IsInFreeze || TargetChar.m_FreezeEnd > 0 || IsFreezeAt(TargetChar.m_Pos) || TargetChar.m_Vel.y > 7.0f);
		if(TargetInDanger && !TargetChar.m_DeepFrozen)
		{
			AutoTrigger = true;
		}
	}

	if(!ManualTrigger && !AutoTrigger)
		return false;

	if(m_DummyRocketSaveCooldown > 0)
		return false;

	// Aim at floor slightly under target to push target upwards
	vec2 BlastSpot = TargetChar.m_Pos + vec2(0.0f, 24.0f);
	vec2 ColTile, ColPos;
	int Hit = Collision()->IntersectLine(DummyChar.m_Pos, BlastSpot, &ColTile, &ColPos);
	vec2 AimSpot = (!Hit || distance(ColPos, BlastSpot) < 50.0f) ? BlastSpot : TargetChar.m_Pos;

	vec2 AimDir = normalize(AimSpot - DummyChar.m_Pos);
	pDummyInput->m_TargetX = round_to_int(AimDir.x * 200.0f);
	pDummyInput->m_TargetY = round_to_int(AimDir.y * 200.0f);
	pDummyInput->m_WantedWeapon = WEAPON_GRENADE + 1;
	pDummyInput->m_Fire = (pDummyInput->m_Fire + 1) | 1;
	m_DummyRocketSaveNeedRelease = true;
	m_DummyRocketSaveCooldown = 18;

	// Stop any movement while shooting
	if(m_DummyAssistedMove)
	{
		pDummyInput->m_Direction = 0;
		pDummyInput->m_Jump = 0;
		m_DummyAssistedMove = false;
	}

	return true;
}

void CArgon::HandleAimbot(CNetObj_PlayerInput *pInput, int DummyIndex)
{
	m_aAimbotLocked[DummyIndex] = false;
	m_aAimbotTargetCid[DummyIndex] = -1;

	if(Client()->State() != IClient::STATE_ONLINE)
	{
		m_vTargetBoxes.clear();
		return;
	}

	if(!CollisionIsValid())
	{
		m_vTargetBoxes.clear();
		return;
	}

	int LocalCid = GameClient()->m_aLocalIds[DummyIndex];
	if(LocalCid < 0 || LocalCid >= MAX_CLIENTS)
	{
		m_vTargetBoxes.clear();
		return;
	}

	if(!GameClient()->m_Snap.m_aCharacters[LocalCid].m_Active || !GameClient()->m_Snap.m_pLocalCharacter)
	{
		m_vTargetBoxes.clear();
		return;
	}

	// Do not override controls if unfreeze or rocket save is executing an emergency shot this tick
	if(m_aNeedReleaseFire[DummyIndex] || m_aRocketSaveNeedRelease[DummyIndex] || m_aSelfUnfreezing[DummyIndex] || m_aSelfUnfreezeFiring[DummyIndex] > 0)
	{
		m_vTargetBoxes.clear();
		return;
	}

	const CCharacterCore &LocalChar = GameClient()->m_aClients[LocalCid].m_Predicted;
	const vec2 LocalPos = LocalChar.m_Pos;
	const vec2 MousePos = GameClient()->m_Controls.m_aMousePos[DummyIndex];
	const vec2 CursorDir = length(MousePos) > 0.001f ? normalize(MousePos) : vec2(0.0f, 1.0f);

	// Weapon detection
	int Weapon = GameClient()->m_Snap.m_pLocalCharacter->m_Weapon;
	if(LocalChar.m_ActiveWeapon >= 0 && LocalChar.m_ActiveWeapon < NUM_WEAPONS)
		Weapon = LocalChar.m_ActiveWeapon;

	bool WeaponAimEnabled = true;
	float WeaponRange = 800.0f;
	float WeaponFov = (float)g_Config.m_ClArgonAimbotFov;
	switch(Weapon)
	{
	case WEAPON_HAMMER:
		WeaponAimEnabled = (g_Config.m_ClArgonAimbotHammer != 0);
		WeaponRange = (float)g_Config.m_ClArgonAimbotHammerRange;
		WeaponFov = (float)g_Config.m_ClArgonAimbotHammerFov;
		break;
	case WEAPON_GUN:
		WeaponAimEnabled = (g_Config.m_ClArgonAimbotGun != 0);
		WeaponRange = (float)g_Config.m_ClArgonAimbotGunRange;
		WeaponFov = (float)g_Config.m_ClArgonAimbotGunFov;
		break;
	case WEAPON_SHOTGUN:
		WeaponAimEnabled = (g_Config.m_ClArgonAimbotShotgun != 0);
		WeaponRange = (float)g_Config.m_ClArgonAimbotShotgunRange;
		WeaponFov = (float)g_Config.m_ClArgonAimbotShotgunFov;
		break;
	case WEAPON_GRENADE:
		WeaponAimEnabled = (g_Config.m_ClArgonAimbotGrenade != 0);
		WeaponRange = (float)g_Config.m_ClArgonAimbotGrenadeRange;
		WeaponFov = (float)g_Config.m_ClArgonAimbotGrenadeFov;
		break;
	case WEAPON_LASER:
		WeaponAimEnabled = (g_Config.m_ClArgonAimbotLaser != 0);
		WeaponRange = (float)g_Config.m_ClArgonAimbotLaserRange;
		WeaponFov = (float)g_Config.m_ClArgonAimbotLaserFov;
		break;
	default:
		WeaponAimEnabled = true;
		WeaponRange = 800.0f;
		WeaponFov = (float)g_Config.m_ClArgonAimbotFov;
		break;
	}

	const bool HookAimEnabled = (g_Config.m_ClArgonAimbotHook != 0);
	const float HookRange = (float)g_Config.m_ClArgonAimbotHookRange;
	const float HookFov = (float)g_Config.m_ClArgonAimbotHookFov;
	const bool IsHooking = (pInput->m_Hook != 0);

	// Evaluate best target
	int BestCid = -1;
	float BestScore = 1e9f;
	vec2 BestPredictedPos = vec2(0, 0);
	bool BestHasLoS = false;
	bool BestCanHook = false;

	int DummyCid = GameClient()->m_aLocalIds[!DummyIndex];

	for(int i = 0; i < MAX_CLIENTS; ++i)
	{
		if(i == LocalCid)
			continue;

		if(!GameClient()->m_Snap.m_aCharacters[i].m_Active)
			continue;

		if(GameClient()->m_aClients[i].m_Team == TEAM_SPECTATORS)
			continue;

		if(g_Config.m_ClArgonAimbotTarget == 2 && i != DummyCid)
			continue;

		int LocalTeam = GameClient()->m_Teams.Team(LocalCid);
		if(LocalTeam > 0 && GameClient()->m_Teams.SameTeam(LocalCid, i) && g_Config.m_ClArgonAimbotTarget != 2)
			continue;

		const bool IsInWar = IsWarPlayer(i);
		if(g_Config.m_ClArgonAimbotTarget == 3 && !IsInWar)
			continue;

		if(g_Config.m_ClArgonAimbotIgnoreFriends && GameClient()->m_aClients[i].m_Friend)
			continue;

		const CCharacterCore &TargetChar = GameClient()->m_aClients[i].m_Predicted;
		const vec2 TargetPos = TargetChar.m_Pos;
		const vec2 TargetVel = TargetChar.m_Vel;
		const vec2 Diff = TargetPos - LocalPos;
		const float Dist = length(Diff);

		if(Dist < 0.1f || Dist > 3000.0f)
			continue;

		// FOV angle check (degrees from crosshair cursor direction)
		vec2 TargetDir = Diff / Dist;
		float Dot = std::clamp(dot(CursorDir, TargetDir), -1.0f, 1.0f);
		float AngleDeg = std::acos(Dot) * (180.0f / pi);

		const float AllowedFov = IsHooking ? HookFov : WeaponFov;
		if(AllowedFov < 360.0f && AngleDeg > AllowedFov * 0.5f)
		{
			// Target is outside allowed FOV cone (prevents aiming behind back)
			continue;
		}

		const bool HasLoS = (Collision()->IntersectLine(LocalPos, TargetPos, nullptr, nullptr) == 0);
		if(g_Config.m_ClArgonAimbotWallCheck && !HasLoS)
			continue;

		const bool CanHook = (Dist <= HookRange) && HasLoS;

		// Calculate predicted position with projectile lead
		vec2 PredPos = TargetPos;
		if(g_Config.m_ClArgonAimbotPredict && Dist > 1.0f)
		{
			if(IsHooking && HookAimEnabled)
			{
				float Ticks = std::clamp(Dist / 80.0f, 0.0f, 15.0f);
				PredPos = TargetPos + TargetVel * Ticks;
			}
			else if(Weapon == WEAPON_LASER || Weapon == WEAPON_HAMMER)
			{
				PredPos = TargetPos;
			}
			else if(Weapon == WEAPON_GRENADE)
			{
				float Ticks = std::clamp(Dist / 20.0f, 0.0f, 40.0f);
				PredPos = TargetPos + TargetVel * Ticks;
				PredPos.y -= 0.5f * 0.5f * Ticks * Ticks;
			}
			else if(Weapon == WEAPON_GUN || Weapon == WEAPON_SHOTGUN)
			{
				float Ticks = std::clamp(Dist / 44.0f, 0.0f, 30.0f);
				PredPos = TargetPos + TargetVel * Ticks;
			}
			else
			{
				float Ticks = std::clamp(Dist / 64.0f, 0.0f, 20.0f);
				PredPos = TargetPos + TargetVel * Ticks;
			}

			if(Collision()->IntersectLine(LocalPos, PredPos, nullptr, nullptr) != 0)
			{
				if(g_Config.m_ClArgonAimbotWallCheck && !HasLoS)
					continue;
				PredPos = TargetPos;
			}
		}

		// Target selection scoring
		float Score = 0.0f;
		if(g_Config.m_ClArgonAimbotTarget == 1) // Nearest player
		{
			Score = Dist;
		}
		else // Nearest to cursor angle (mode 0, dummy mode 2, war mode 3)
		{
			Score = AngleDeg * 10.0f + Dist * 0.25f;
		}

		// Prefer targets with line of sight
		if(!HasLoS)
			Score += 2000.0f;

		// Strongly prioritize players on the War list
		if(IsInWar && g_Config.m_ClArgonAimbotPrioritizeWar)
			Score -= 5000.0f;

		if(Score < BestScore)
		{
			BestScore = Score;
			BestCid = i;
			BestPredictedPos = PredPos;
			BestHasLoS = HasLoS;
			BestCanHook = CanHook;
		}
	}

	if(BestCid != -1)
	{
		m_aAimbotLocked[DummyIndex] = true;
		m_aAimbotTargetCid[DummyIndex] = BestCid;
		m_aAimbotTargetPos[DummyIndex] = BestPredictedPos;

		// Check ranges and permissions
		const float TargetDist = distance(LocalPos, BestPredictedPos);
		bool InRange = false;
		if(IsHooking)
		{
			InRange = HookAimEnabled && (TargetDist <= HookRange);
		}
		else
		{
			InRange = WeaponAimEnabled && (TargetDist <= WeaponRange);
		}

		// Determine silent mode for current action
		bool IsSilent = (g_Config.m_ClArgonAimbotSilent != 0);
		if(IsHooking)
		{
			if(g_Config.m_ClArgonAimbotHookSilent != 0)
				IsSilent = true;
		}
		else
		{
			switch(Weapon)
			{
			case WEAPON_HAMMER:
				if(g_Config.m_ClArgonAimbotHammerSilent != 0)
					IsSilent = true;
				break;
			case WEAPON_GUN:
				if(g_Config.m_ClArgonAimbotGunSilent != 0)
					IsSilent = true;
				break;
			case WEAPON_SHOTGUN:
				if(g_Config.m_ClArgonAimbotShotgunSilent != 0)
					IsSilent = true;
				break;
			case WEAPON_GRENADE:
				if(g_Config.m_ClArgonAimbotGrenadeSilent != 0)
					IsSilent = true;
				break;
			case WEAPON_LASER:
				if(g_Config.m_ClArgonAimbotLaserSilent != 0)
					IsSilent = true;
				break;
			}
		}

		// Check when to actually aim:
		// 1. Key held (+argon_aimbot)
		// 2. Master aimbot is active
		// In non-silent mode: user specifically wants "наводит курсор по типу при ударе" (when firing/striking or hooking or holding key)
		// rather than constantly locking mouse 24/7!
		const bool KeyHeld = m_aAimbotKeyHeld[DummyIndex];
		const bool MasterOn = (g_Config.m_ClArgonAimbot != 0);
		const bool IsFiring = ((pInput->m_Fire & 1) != 0);
		const bool IsAttacking = IsFiring || IsHooking;

		bool ShouldAim = false;
		if(KeyHeld)
		{
			ShouldAim = true;
		}
		else if(MasterOn)
		{
			if(IsSilent)
			{
				ShouldAim = IsAttacking || (g_Config.m_ClArgonAimbotAutofire && BestHasLoS && InRange);
			}
			else
			{
				// Non-silent mode ("наводка"): only aim when attacking/striking (e.g. hammer hit, shooting, or hooking)!
				// Does not aim continuously 24/7.
				ShouldAim = IsAttacking;
			}
		}

		if(g_Config.m_ClArgonAimbotWallCheck && !BestHasLoS)
		{
			ShouldAim = false;
		}

		if(ShouldAim && InRange && (BestHasLoS || IsHooking))
		{
			vec2 AimDir = BestPredictedPos - LocalPos;
			if(length(AimDir) > 0.001f)
			{
				if(IsSilent)
				{
					// Silent aim: only set outgoing packet targets, leave mouse pos and camera untouched!
					pInput->m_TargetX = (int)AimDir.x;
					pInput->m_TargetY = (int)AimDir.y;
				}
				else
				{
					// Non-silent: snap crosshair to target and set input
					float CurDist = length(MousePos);
					if(CurDist < 100.0f || CurDist > 600.0f)
						CurDist = 200.0f;
					vec2 NewMouse = normalize(AimDir) * CurDist;
					GameClient()->m_Controls.m_aMousePos[DummyIndex] = NewMouse;
					GameClient()->m_Controls.ClampMousePos();

					pInput->m_TargetX = (int)GameClient()->m_Controls.m_aMousePos[DummyIndex].x;
					pInput->m_TargetY = (int)GameClient()->m_Controls.m_aMousePos[DummyIndex].y;
				}

				if(g_Config.m_ClArgonAimbotAutofire && BestHasLoS && !IsHooking)
				{
					pInput->m_Fire = (pInput->m_Fire + 1) | 1;
				}
			}
		}
	}
	else
	{
		m_aAimbotLocked[DummyIndex] = false;
		m_aAimbotTargetCid[DummyIndex] = -1;
	}
}

void CArgon::OnRender()
{
	if(m_PendingAutoVote && Client()->State() == IClient::STATE_ONLINE && time_get() >= m_AutoVoteTriggerTime)
	{
		m_PendingAutoVote = false;
		GameClient()->m_Voting.Vote(m_AutoVoteVal);
		Notify(m_AutoVoteVal < 0 ? "Auto Voted: NO (F4)" : "Auto Voted: YES (F3)", ColorRGBA(0.3f, 0.9f, 0.4f, 1.0f));
	}

	if(Client()->State() != IClient::STATE_ONLINE && Client()->State() != IClient::STATE_DEMOPLAYBACK)
		return;

	if(!CollisionIsValid())
		return;

	// Save screen mapping before drawing world objects
	const CScreenRect SavedWorldPrevScreen = Graphics()->GetScreen();

	if(const CMapItemGroup *pGameGroup = GameClient()->Layers()->GameGroup())
	{
		const int ParallaxZoom = std::clamp(std::max(pGameGroup->m_ParallaxX, pGameGroup->m_ParallaxY), 0, 100);
		const CScreenRect WorldScreen = Graphics()->MapScreenToWorld(
			GameClient()->m_Camera.m_Center.x, GameClient()->m_Camera.m_Center.y,
			pGameGroup->m_ParallaxX, pGameGroup->m_ParallaxY, (float)ParallaxZoom,
			pGameGroup->m_OffsetX, pGameGroup->m_OffsetY,
			Graphics()->ScreenAspect(), GameClient()->m_Camera.m_Zoom);
		Graphics()->MapScreen(WorldScreen);
	}
	else
	{
		float Width = 0.0f;
		float Height = 0.0f;
		Graphics()->CalcScreenParams(Graphics()->ScreenAspect(), GameClient()->m_Camera.m_Zoom, &Width, &Height);
		Graphics()->MapScreen(CScreenRect(GameClient()->m_Camera.m_Center.x - Width * 0.5f, GameClient()->m_Camera.m_Center.y - Height * 0.5f, Width, Height));
	}

	const CScreenRect WorldScreen = Graphics()->GetScreen();

	RenderBlockAssist();

	// 1. Draw Full Square Target Boxes around players
	if(g_Config.m_ClArgonAimbotTargetBoxes)
	{
		int LocalCid = GameClient()->m_aLocalIds[g_Config.m_ClDummy];
		int LockedCid = m_aAimbotTargetCid[g_Config.m_ClDummy];
		vec2 LocalPos = (LocalCid >= 0 && LocalCid < MAX_CLIENTS && GameClient()->m_Snap.m_aCharacters[LocalCid].m_Active) ?
					GameClient()->m_aClients[LocalCid].m_RenderPos :
					GameClient()->m_Camera.m_Center;

		// Exact Tee character physical hitbox half-size (28.0f = 56x56 px square tightly fitting the Tee hitbox)
		const float S = 28.0f;
		const float Thickness = std::clamp(2.5f * GameClient()->m_Camera.m_Zoom, 2.2f, 3.8f);
		const float R = std::clamp(4.0f * GameClient()->m_Camera.m_Zoom, 3.5f, 5.0f); // Subtle corner rounding

		for(int i = 0; i < MAX_CLIENTS; ++i)
		{
			if(i == LocalCid)
				continue;
			if(!GameClient()->m_Snap.m_aCharacters[i].m_Active)
				continue;
			if(GameClient()->m_aClients[i].m_Team == TEAM_SPECTATORS)
				continue;

			vec2 Pos = GameClient()->m_aClients[i].m_RenderPos;
			if(length(Pos) < 1.0f)
				Pos = vec2(GameClient()->m_Snap.m_aCharacters[i].m_Cur.m_X, GameClient()->m_Snap.m_aCharacters[i].m_Cur.m_Y);
			if(length(Pos) < 1.0f)
				continue;
			if(distance(LocalPos, Pos) > 2500.0f)
				continue;

			// Viewport bounds culling
			if(Pos.x + S < WorldScreen.m_TopLeft.x || Pos.x - S > WorldScreen.m_BottomRight.x ||
				Pos.y + S < WorldScreen.m_TopLeft.y || Pos.y - S > WorldScreen.m_BottomRight.y)
				continue;

			bool HasLoS = (Collision()->IntersectLine(LocalPos, Pos, nullptr, nullptr) == 0);
			bool IsLocked = (i == LockedCid && m_aAimbotLocked[g_Config.m_ClDummy]);
			const bool IsInWar = IsWarPlayer(i);
			const bool IsFriend = GameClient()->m_aClients[i].m_Friend;

			ColorRGBA BoxColor;
			if(IsInWar)
			{
				BoxColor = HasLoS ? ColorRGBA(1.0f, 0.1f, 0.1f, 1.0f) : ColorRGBA(0.85f, 0.1f, 0.1f, 0.5f);
			}
			else if(IsLocked)
			{
				if(HasLoS)
					BoxColor = ColorRGBA(1.0f, 0.65f, 0.05f, 1.0f); // Yellow-Orange (aggro with line of sight)
				else
					BoxColor = ColorRGBA(1.0f, 0.2f, 0.2f, 0.85f); // Red (behind solid wall)
			}
			else if(IsFriend)
			{
				BoxColor = HasLoS ? ColorRGBA(0.2f, 0.9f, 0.35f, 0.9f) : ColorRGBA(0.2f, 0.9f, 0.35f, 0.45f); // Friend
			}
			else
			{
				if(HasLoS)
					BoxColor = ColorRGBA(1.0f, 0.85f, 0.2f, 0.85f); // Visible player
				else
					BoxColor = ColorRGBA(0.95f, 0.25f, 0.25f, 0.45f); // Behind wall
			}

			const float Left = Pos.x - S;
			const float Right = Pos.x + S;
			const float Top = Pos.y - S;
			const float Bottom = Pos.y + S;
			const float BoxSize = S * 2.0f;

			// Draw subtle translucent quad background with matching slightly rounded corners
			Graphics()->BlendNormal();
			Graphics()->DrawRect(Left, Top, BoxSize, BoxSize, ColorRGBA(BoxColor.r, BoxColor.g, BoxColor.b, BoxColor.a * 0.16f), IGraphics::CORNER_ALL, R);

			// Draw clean closed border with slightly rounded corners
			Graphics()->TextureClear();
			Graphics()->QuadsBegin();
			Graphics()->SetColor(BoxColor);

			// 4 straight edge quads
			IGraphics::CQuadItem aBorderQuads[4] = {
				IGraphics::CQuadItem(Left + R, Top, BoxSize - R * 2.0f, Thickness),
				IGraphics::CQuadItem(Left + R, Bottom - Thickness, BoxSize - R * 2.0f, Thickness),
				IGraphics::CQuadItem(Left, Top + R, Thickness, BoxSize - R * 2.0f),
				IGraphics::CQuadItem(Right - Thickness, Top + R, Thickness, BoxSize - R * 2.0f)};
			Graphics()->QuadsDrawTL(aBorderQuads, 4);

			// 4 corner arcs connecting the edges smoothly
			const struct
			{
				vec2 m_Center;
				float m_StartAngle;
			} aCornerArcs[4] = {
				{vec2(Left + R, Top + R), pi}, // Top-Left (180 to 270 deg)
				{vec2(Right - R, Top + R), 1.5f * pi}, // Top-Right (270 to 360 deg)
				{vec2(Right - R, Bottom - R), 0.0f}, // Bottom-Right (0 to 90 deg)
				{vec2(Left + R, Bottom - R), 0.5f * pi} // Bottom-Left (90 to 180 deg)
			};

			const int Segs = 3;
			const float AngleStep = (0.5f * pi) / (float)Segs;
			const float RInner = std::max(0.1f, R - Thickness);
			IGraphics::CFreeformItem aArcQuads[12];
			int ArcQuadCount = 0;

			for(const auto &Corner : aCornerArcs)
			{
				for(int s = 0; s < Segs; ++s)
				{
					const float a1 = Corner.m_StartAngle + (float)s * AngleStep;
					const float a2 = Corner.m_StartAngle + (float)(s + 1) * AngleStep;
					const vec2 d1(std::cos(a1), std::sin(a1));
					const vec2 d2(std::cos(a2), std::sin(a2));
					const vec2 o1 = Corner.m_Center + d1 * R;
					const vec2 o2 = Corner.m_Center + d2 * R;
					const vec2 i1 = Corner.m_Center + d1 * RInner;
					const vec2 i2 = Corner.m_Center + d2 * RInner;
					aArcQuads[ArcQuadCount++] = IGraphics::CFreeformItem(o1, o2, i2, i1);
				}
			}
			Graphics()->QuadsDrawFreeform(aArcQuads, ArcQuadCount);

			if(IsLocked)
			{
				const float CrossLen = 6.0f;
				const float CrossThick = std::max(1.2f, Thickness * 0.75f);
				IGraphics::CQuadItem aCrossQuads[2] = {
					IGraphics::CQuadItem(Pos.x - CrossLen, Pos.y - CrossThick * 0.5f, CrossLen * 2.0f, CrossThick),
					IGraphics::CQuadItem(Pos.x - CrossThick * 0.5f, Pos.y - CrossLen, CrossThick, CrossLen * 2.0f)};
				Graphics()->QuadsDrawTL(aCrossQuads, 2);
			}
			Graphics()->QuadsEnd();

			if(IsInWar)
			{
				TextRender()->TextColor(1.0f, 0.2f, 0.2f, 1.0f);
				TextRender()->Text(Pos.x - 14.0f, Top - 12.0f, 10.0f, "[WAR]", -1.0f);
				TextRender()->TextColor(1.0f, 1.0f, 1.0f, 1.0f);
			}
		}
	}

	static std::vector<IGraphics::CLineItem> s_vLines;
	s_vLines.clear();

	// 2. Trajectory and Ricochet Visuals
	if(g_Config.m_ClArgonAutoUnfreezeVisual && m_Visual.m_Active)
	{
		if(m_Visual.m_Timeout > 0)
		{
			m_Visual.m_Timeout--;
			float Alpha = std::clamp((float)m_Visual.m_Timeout / 30.0f, 0.0f, 1.0f);

			Graphics()->TextureClear();

			// Trajectory line (Cyan)
			if(m_Visual.m_vTrajectory.size() >= 2)
			{
				s_vLines.clear();
				s_vLines.reserve(m_Visual.m_vTrajectory.size() - 1);
				for(size_t i = 0; i + 1 < m_Visual.m_vTrajectory.size(); ++i)
				{
					s_vLines.emplace_back(m_Visual.m_vTrajectory[i], m_Visual.m_vTrajectory[i + 1]);
				}
				Graphics()->LinesBegin();
				Graphics()->SetColor(ColorRGBA(0.0f, 0.85f, 1.0f, Alpha * 0.8f));
				Graphics()->LinesDraw(s_vLines.data(), s_vLines.size());
				Graphics()->LinesEnd();
			}

			// Laser ricochet lines (Magenta)
			s_vLines.clear();
			s_vLines.emplace_back(m_Visual.m_RayStart, m_Visual.m_WallHit);
			s_vLines.emplace_back(m_Visual.m_WallHit, m_Visual.m_BounceEnd);
			Graphics()->LinesBegin();
			Graphics()->SetColor(ColorRGBA(1.0f, 0.2f, 0.85f, Alpha * 0.95f));
			Graphics()->LinesDraw(s_vLines.data(), s_vLines.size());
			Graphics()->LinesEnd();

			// Draw indicator cross at predicted unfreeze hit point (Yellow)
			s_vLines.clear();
			vec2 HitPt = m_Visual.m_TargetPos;
			s_vLines.emplace_back(HitPt + vec2(-10.0f, 0.0f), HitPt + vec2(10.0f, 0.0f));
			s_vLines.emplace_back(HitPt + vec2(0.0f, -10.0f), HitPt + vec2(0.0f, 10.0f));
			Graphics()->LinesBegin();
			Graphics()->SetColor(ColorRGBA(1.0f, 0.9f, 0.1f, Alpha));
			Graphics()->LinesDraw(s_vLines.data(), s_vLines.size());
			Graphics()->LinesEnd();
		}
		else
		{
			m_Visual.m_Active = false;
		}
	}

	// 3. Learned Block Throw Visuals
	if(g_Config.m_ClArgonBlockVisuals && !m_vLearnedBlockManeuvers.empty())
	{
		Graphics()->TextureClear();

		// Draw trajectories, footwork, and throw aim vectors
		for(const auto &Maneuver : m_vLearnedBlockManeuvers)
		{
			float WinChance = Maneuver.SuccessRate();
			ColorRGBA TrajColor;
			if(WinChance >= 0.70f)
				TrajColor = ColorRGBA(0.1f, 1.0f, 0.4f, 0.85f); // High winrate: bright green
			else if(WinChance >= 0.40f)
				TrajColor = ColorRGBA(1.0f, 0.85f, 0.1f, 0.80f); // Medium: yellow/gold
			else
				TrajColor = ColorRGBA(1.0f, 0.25f, 0.25f, 0.75f); // Low: red/orange

			s_vLines.clear();
			// Arc from victim position to freeze landing
			s_vLines.emplace_back(Maneuver.m_VictimPos, Maneuver.m_FreezePos);
			if(Maneuver.m_HadAnchor)
				s_vLines.emplace_back(Maneuver.m_PerchPos, Maneuver.m_AnchorPos);

			// Footwork repositioning line (perch -> perch + reposition)
			if(length(Maneuver.m_RepositionOffset) > 4.0f)
				s_vLines.emplace_back(Maneuver.m_PerchPos, Maneuver.m_PerchPos + Maneuver.m_RepositionOffset);

			// Throw aim vector from victim
			if(length(Maneuver.m_ThrowAim) > 0.1f)
				s_vLines.emplace_back(Maneuver.m_VictimPos, Maneuver.m_VictimPos + Maneuver.m_ThrowAim * 32.0f);

			Graphics()->LinesBegin();
			Graphics()->SetColor(TrajColor);
			Graphics()->LinesDraw(s_vLines.data(), s_vLines.size());
			Graphics()->LinesEnd();
		}

		// Draw indicator markers at landing freeze spots, ceiling anchors, and footwork steps
		Graphics()->QuadsBegin();
		for(const auto &Maneuver : m_vLearnedBlockManeuvers)
		{
			float WinChance = Maneuver.SuccessRate();
			ColorRGBA SpotColor = (WinChance >= 0.6f) ? ColorRGBA(0.1f, 1.0f, 0.3f, 0.8f) : ColorRGBA(1.0f, 0.4f, 0.1f, 0.75f);
			Graphics()->SetColor(SpotColor);
			IGraphics::CQuadItem Quad(Maneuver.m_FreezePos.x - 7.0f, Maneuver.m_FreezePos.y - 7.0f, 14.0f, 14.0f);
			Graphics()->QuadsDrawTL(&Quad, 1);

			if(Maneuver.m_HadAnchor)
			{
				Graphics()->SetColor(ColorRGBA(1.0f, 0.85f, 0.2f, 0.75f));
				IGraphics::CQuadItem AnchorQuad(Maneuver.m_AnchorPos.x - 5.0f, Maneuver.m_AnchorPos.y - 5.0f, 10.0f, 10.0f);
				Graphics()->QuadsDrawTL(&AnchorQuad, 1);
			}

			// Footwork destination quad (Cyan marker)
			if(length(Maneuver.m_RepositionOffset) > 4.0f)
			{
				vec2 Repos = Maneuver.m_PerchPos + Maneuver.m_RepositionOffset;
				Graphics()->SetColor(ColorRGBA(0.2f, 0.8f, 1.0f, 0.75f));
				IGraphics::CQuadItem ReposQuad(Repos.x - 4.0f, Repos.y - 4.0f, 8.0f, 8.0f);
				Graphics()->QuadsDrawTL(&ReposQuad, 1);
			}
		}
		Graphics()->QuadsEnd();

		// Draw telemetry tags: WinRate %, Attempt count, Hold ticks, Fling speed, Hammer distance
		for(const auto &Maneuver : m_vLearnedBlockManeuvers)
		{
			char aTag[128];
			if(Maneuver.m_Hammered && Maneuver.m_HammerStrikeDist > 10.0f)
			{
				str_format(aTag, sizeof(aTag), "%.0f%% (%d/%d) H:%dt V:%.0f Hm:%.0fpx",
					Maneuver.SuccessRate() * 100.0f, Maneuver.m_SuccessCount, Maneuver.m_AttemptCount,
					Maneuver.m_HookHoldTicks, length(Maneuver.m_ThrowVel), Maneuver.m_HammerStrikeDist);
			}
			else
			{
				str_format(aTag, sizeof(aTag), "%.0f%% (%d/%d) H:%dt V:%.0f",
					Maneuver.SuccessRate() * 100.0f, Maneuver.m_SuccessCount, Maneuver.m_AttemptCount,
					Maneuver.m_HookHoldTicks, length(Maneuver.m_ThrowVel));
			}

			float WinRate = Maneuver.SuccessRate();
			if(WinRate >= 0.70f)
				TextRender()->TextColor(0.2f, 1.0f, 0.4f, 0.95f);
			else if(WinRate >= 0.40f)
				TextRender()->TextColor(1.0f, 0.85f, 0.1f, 0.95f);
			else
				TextRender()->TextColor(1.0f, 0.3f, 0.3f, 0.95f);

			TextRender()->Text(Maneuver.m_PerchPos.x - 30.0f, Maneuver.m_PerchPos.y - 20.0f, 9.0f, aTag, -1.0f);
		}
		TextRender()->TextColor(1.0f, 1.0f, 1.0f, 1.0f);
	}

	// 3B. Learned Danger Zones / Mistake Visuals (Red Hazard Markers)
	if(g_Config.m_ClArgonBlockVisuals && !m_vLearnedDangerZones.empty())
	{
		Graphics()->TextureClear();
		s_vLines.clear();

		for(const auto &Danger : m_vLearnedDangerZones)
		{
			vec2 P = Danger.m_VulnerablePos;
			// Hazard X cross
			s_vLines.emplace_back(P + vec2(-12.0f, -12.0f), P + vec2(12.0f, 12.0f));
			s_vLines.emplace_back(P + vec2(-12.0f, 12.0f), P + vec2(12.0f, -12.0f));
			// Line towards threat attacker
			s_vLines.emplace_back(P, Danger.m_ThreatPos);
			// Line towards fatal freeze landing
			s_vLines.emplace_back(P, Danger.m_FreezeLanding);
		}

		if(!s_vLines.empty())
		{
			Graphics()->LinesBegin();
			Graphics()->SetColor(ColorRGBA(1.0f, 0.15f, 0.15f, 0.85f));
			Graphics()->LinesDraw(s_vLines.data(), s_vLines.size());
			Graphics()->LinesEnd();
		}

		Graphics()->QuadsBegin();
		for(const auto &Danger : m_vLearnedDangerZones)
		{
			Graphics()->SetColor(ColorRGBA(1.0f, 0.2f, 0.2f, 0.75f));
			IGraphics::CQuadItem Quad(Danger.m_VulnerablePos.x - 6.0f, Danger.m_VulnerablePos.y - 6.0f, 12.0f, 12.0f);
			Graphics()->QuadsDrawTL(&Quad, 1);
		}
		Graphics()->QuadsEnd();

		for(const auto &Danger : m_vLearnedDangerZones)
		{
			char aDangerTag[64];
			str_format(aDangerTag, sizeof(aDangerTag), "[DANGER x%d]", Danger.m_OccurrenceCount);
			TextRender()->TextColor(1.0f, 0.2f, 0.2f, 0.95f);
			TextRender()->Text(Danger.m_VulnerablePos.x - 22.0f, Danger.m_VulnerablePos.y - 18.0f, 9.0f, aDangerTag, -1.0f);
		}
		TextRender()->TextColor(1.0f, 1.0f, 1.0f, 1.0f);
	}

	// 3C. Opponent Playstyle Visual Badges
	if(g_Config.m_ClArgonBlockVisuals && !m_vOpponentProfiles.empty())
	{
		for(int i = 0; i < MAX_CLIENTS; ++i)
		{
			if(!GameClient()->m_Snap.m_aCharacters[i].m_Active || i == GameClient()->m_Snap.m_LocalClientId)
				continue;
			const COpponentProfile *pProf = FindOpponentProfile(GameClient()->m_aClients[i].m_aName);
			if(!pProf || pProf->m_TimesEncountered < 6)
				continue;

			vec2 Pos = GameClient()->m_aClients[i].m_RenderPos;
			char aStyleTag[64];
			if(pProf->m_Aggression >= 0.58f)
			{
				str_format(aStyleTag, sizeof(aStyleTag), "[RUSHER %d%%]", (int)(pProf->m_Aggression * 100.0f));
				TextRender()->TextColor(1.0f, 0.3f, 0.2f, 0.95f);
			}
			else if(pProf->m_Aggression <= 0.35f)
			{
				str_format(aStyleTag, sizeof(aStyleTag), "[CAMPER %d%%]", (int)((1.0f - pProf->m_Aggression) * 100.0f));
				TextRender()->TextColor(0.2f, 0.8f, 1.0f, 0.95f);
			}
			else if(pProf->m_JumpFrequency >= 0.45f)
			{
				str_copy(aStyleTag, "[ACROBAT]");
				TextRender()->TextColor(1.0f, 0.85f, 0.2f, 0.95f);
			}
			else
			{
				str_copy(aStyleTag, "[BALANCED]");
				TextRender()->TextColor(0.7f, 0.7f, 0.7f, 0.85f);
			}
			TextRender()->Text(Pos.x - 24.0f, Pos.y - 32.0f, 8.5f, aStyleTag, -1.0f);
		}
		TextRender()->TextColor(1.0f, 1.0f, 1.0f, 1.0f);
	}

	// 4. Weapon Trajectory
	if(g_Config.m_ClArgonWeaponTraj)
	{
		int LocalCid = GameClient()->m_Snap.m_LocalClientId;
		if(LocalCid < 0 || LocalCid >= MAX_CLIENTS || !GameClient()->m_Snap.m_aCharacters[LocalCid].m_Active)
			LocalCid = GameClient()->m_aLocalIds[g_Config.m_ClDummy];

		if(LocalCid >= 0 && LocalCid < MAX_CLIENTS && GameClient()->m_Snap.m_aCharacters[LocalCid].m_Active)
		{
			vec2 Pos = GameClient()->m_aClients[LocalCid].m_RenderPos;
			vec2 CrosshairPos = GameClient()->m_Controls.m_aTargetPos[g_Config.m_ClDummy];
			vec2 AimDiff = CrosshairPos - Pos;
			vec2 AimDir = (length(AimDiff) > 0.001f) ? normalize(AimDiff) : vec2(1.0f, 0.0f);

			int Weapon = GameClient()->m_Snap.m_aCharacters[LocalCid].m_Cur.m_Weapon;
			bool DrawWep = false;
			if(Weapon == WEAPON_GUN && g_Config.m_ClArgonWeaponTrajGun)
				DrawWep = true;
			if(Weapon == WEAPON_SHOTGUN && g_Config.m_ClArgonWeaponTrajShotgun)
				DrawWep = true;
			if(Weapon == WEAPON_GRENADE && g_Config.m_ClArgonWeaponTrajGrenade)
				DrawWep = true;
			if(Weapon == WEAPON_LASER && g_Config.m_ClArgonWeaponTrajLaser)
				DrawWep = true;

			if(DrawWep)
			{
				float Opacity = std::clamp((float)g_Config.m_ClArgonWeaponTrajOpacity * 0.01f, 0.1f, 1.0f);
				int Ticks = std::clamp(g_Config.m_ClArgonWeaponTrajTicks, 10, 150);
				const CTuningParams &Tune = GameClient()->m_aTuning[g_Config.m_ClDummy];
				vec2 ProjStart = Pos + AimDir * 21.0f;

				Graphics()->TextureClear();

				if(Weapon == WEAPON_LASER)
				{
					vec2 aFrom[8], aTo[8];
					int Segs = TraceLaserSegments(Pos, AimDir, Tune, 4, aFrom, aTo);
					s_vLines.clear();
					for(int s = 0; s < Segs; ++s)
						s_vLines.emplace_back(aFrom[s], aTo[s]);

					Graphics()->LinesBegin();
					Graphics()->SetColor(ColorRGBA(0.2f, 0.8f, 1.0f, Opacity));
					Graphics()->LinesDraw(s_vLines.data(), s_vLines.size());
					Graphics()->LinesEnd();
				}
				else if(Weapon == WEAPON_GRENADE)
				{
					s_vLines.clear();
					std::vector<vec2> Bounces;
					vec2 PrevPos = ProjStart;
					vec2 CurStartPos = ProjStart;
					vec2 CurDir = AimDir;
					float StartTime = 0.0f;

					for(int t = 1; t <= Ticks; ++t)
					{
						float Time = (float)t * 0.02f;
						vec2 NextPos = CalcPos(CurStartPos, CurDir, Tune.m_GrenadeCurvature, Tune.m_GrenadeSpeed, Time - StartTime);
						vec2 HitPos;
						if(Collision()->IntersectLine(PrevPos, NextPos, nullptr, &HitPos))
						{
							s_vLines.emplace_back(PrevPos, HitPos);
							if(g_Config.m_ClArgonWeaponTrajBounces)
								Bounces.push_back(HitPos);
							CurStartPos = HitPos;
							CurDir = vec2(CurDir.x * -0.5f, CurDir.y * -0.5f);
							StartTime = Time;
							PrevPos = HitPos;
						}
						else
						{
							s_vLines.emplace_back(PrevPos, NextPos);
							PrevPos = NextPos;
						}
					}

					Graphics()->LinesBegin();
					Graphics()->SetColor(ColorRGBA(1.0f, 0.4f, 0.1f, Opacity));
					Graphics()->LinesDraw(s_vLines.data(), s_vLines.size());
					Graphics()->LinesEnd();

					if(g_Config.m_ClArgonWeaponTrajMarker && !s_vLines.empty())
					{
						Graphics()->QuadsBegin();
						Graphics()->SetColor(ColorRGBA(1.0f, 0.2f, 0.1f, Opacity));
						IGraphics::CQuadItem Quad(PrevPos.x - 4.0f, PrevPos.y - 4.0f, 8.0f, 8.0f);
						Graphics()->QuadsDrawTL(&Quad, 1);
						Graphics()->QuadsEnd();
					}
					if(!Bounces.empty())
					{
						Graphics()->QuadsBegin();
						Graphics()->SetColor(ColorRGBA(1.0f, 0.9f, 0.2f, Opacity));
						for(const auto &B : Bounces)
						{
							IGraphics::CQuadItem BQuad(B.x - 3.0f, B.y - 3.0f, 6.0f, 6.0f);
							Graphics()->QuadsDrawTL(&BQuad, 1);
						}
						Graphics()->QuadsEnd();
					}
				}
				else // Gun / Shotgun
				{
					s_vLines.clear();
					vec2 PrevPos = ProjStart;
					vec2 FinalPos = ProjStart;
					float Curvature = (Weapon == WEAPON_GUN) ? Tune.m_GunCurvature : Tune.m_ShotgunCurvature;
					float Speed = (Weapon == WEAPON_GUN) ? Tune.m_GunSpeed : Tune.m_ShotgunSpeed;

					for(int t = 1; t <= Ticks; ++t)
					{
						float Time = (float)t * 0.02f;
						vec2 NextPos = CalcPos(ProjStart, AimDir, Curvature, Speed, Time);
						vec2 HitPos;
						if(Collision()->IntersectLine(PrevPos, NextPos, nullptr, &HitPos))
						{
							s_vLines.emplace_back(PrevPos, HitPos);
							FinalPos = HitPos;
							break;
						}
						else
						{
							s_vLines.emplace_back(PrevPos, NextPos);
							PrevPos = NextPos;
							FinalPos = NextPos;
						}
					}

					Graphics()->LinesBegin();
					Graphics()->SetColor(ColorRGBA(1.0f, 0.9f, 0.3f, Opacity));
					Graphics()->LinesDraw(s_vLines.data(), s_vLines.size());
					Graphics()->LinesEnd();

					if(g_Config.m_ClArgonWeaponTrajMarker)
					{
						Graphics()->QuadsBegin();
						Graphics()->SetColor(ColorRGBA(1.0f, 0.8f, 0.2f, Opacity));
						IGraphics::CQuadItem Quad(FinalPos.x - 3.5f, FinalPos.y - 3.5f, 7.0f, 7.0f);
						Graphics()->QuadsDrawTL(&Quad, 1);
						Graphics()->QuadsEnd();
					}
				}
			}
		}
	}

	// 5. Bullet Line (airborne tracers)
	if(g_Config.m_ClArgonBulletLine)
	{
		float Opacity = std::clamp((float)g_Config.m_ClArgonBulletLineOpacity * 0.01f, 0.1f, 1.0f);
		int LocalId = GameClient()->m_aLocalIds[g_Config.m_ClDummy];
		CGameWorld &World = GameClient()->m_PrevPredictedWorld;
		for(auto *pProj = (CProjectile *)World.FindFirst(CGameWorld::ENTTYPE_PROJECTILE); pProj; pProj = (CProjectile *)pProj->NextEntity())
		{
			int Owner = pProj->GetOwner();
			if(Owner == LocalId && !g_Config.m_ClArgonBulletLineLocal)
				continue;
			if(Owner >= 0 && Owner < MAX_CLIENTS && GameClient()->m_aClients[Owner].m_Team == GameClient()->m_aClients[LocalId].m_Team && Owner != LocalId && !g_Config.m_ClArgonBulletLineTeam)
				continue;
			if(Owner >= 0 && Owner < MAX_CLIENTS && GameClient()->m_aClients[Owner].m_Team != GameClient()->m_aClients[LocalId].m_Team && !g_Config.m_ClArgonBulletLineEnemy)
				continue;

			vec2 StartPos = pProj->m_Pos;
			vec2 Dir = pProj->GetDirection();
			vec2 EndPos = StartPos + Dir * 32.0f;

			s_vLines.clear();
			s_vLines.emplace_back(StartPos, EndPos);
			Graphics()->LinesBegin();
			Graphics()->SetColor(ColorRGBA(0.3f, 0.85f, 1.0f, Opacity));
			Graphics()->LinesDraw(s_vLines.data(), s_vLines.size());
			Graphics()->LinesEnd();

			if(g_Config.m_ClArgonBulletLineEndMarker)
			{
				Graphics()->QuadsBegin();
				Graphics()->SetColor(ColorRGBA(1.0f, 1.0f, 1.0f, Opacity));
				IGraphics::CQuadItem Head(EndPos.x - 2.5f, EndPos.y - 2.5f, 5.0f, 5.0f);
				Graphics()->QuadsDrawTL(&Head, 1);
				Graphics()->QuadsEnd();
			}
		}
	}

	// 5.5 HUD Snap Tracers
	if(g_Config.m_ClArgonHudTracers)
	{
		int LocalId = GameClient()->m_aLocalIds[g_Config.m_ClDummy];
		if(LocalId >= 0 && LocalId < MAX_CLIENTS && GameClient()->m_Snap.m_aCharacters[LocalId].m_Active)
		{
			vec2 LocalPos = GameClient()->m_aClients[LocalId].m_RenderPos;
			float Thickness = std::clamp((float)g_Config.m_ClArgonHudTracersThickness, 1.0f, 10.0f);
			for(int i = 0; i < MAX_CLIENTS; ++i)
			{
				if(i == LocalId || !GameClient()->m_Snap.m_aCharacters[i].m_Active)
					continue;
				if(GameClient()->m_aClients[i].m_Friend)
					continue;
				vec2 TargetPos = GameClient()->m_aClients[i].m_RenderPos;
				s_vLines.clear();
				s_vLines.emplace_back(LocalPos, TargetPos);
				Graphics()->LinesBegin();
				Graphics()->SetColor(ColorRGBA(1.0f, 0.2f, 0.2f, 0.75f));
				Graphics()->LinesDraw(s_vLines.data(), s_vLines.size());
				Graphics()->LinesEnd();

				if(g_Config.m_ClArgonHudTracersShowHits)
				{
					Graphics()->QuadsBegin();
					Graphics()->SetColor(ColorRGBA(1.0f, 0.8f, 0.2f, 0.85f));
					IGraphics::CQuadItem Hit(TargetPos.x - 3.0f, TargetPos.y - 3.0f, 6.0f, 6.0f);
					Graphics()->QuadsDrawTL(&Hit, 1);
					Graphics()->QuadsEnd();
				}
			}
		}
	}

	// 6. Player Prediction
	if(g_Config.m_ClArgonPlayerPred)
	{
		int LocalCid = GameClient()->m_aLocalIds[g_Config.m_ClDummy];
		const CTuningParams &Tune = GameClient()->m_aTuning[g_Config.m_ClDummy];
		float Opacity = std::clamp((float)g_Config.m_ClArgonPlayerPredOpacity * 0.01f, 0.1f, 1.0f);
		int Ticks = std::clamp(g_Config.m_ClArgonPlayerPredTicks, 10, 150);

		for(int Cid = 0; Cid < MAX_CLIENTS; ++Cid)
		{
			if(Cid != LocalCid && !g_Config.m_ClArgonPlayerPredOthers)
				continue;
			if(!GameClient()->m_Snap.m_aCharacters[Cid].m_Active)
				continue;

			CCharacterCore Core = (Cid == LocalCid) ? GameClient()->m_aClients[Cid].m_Predicted : GameClient()->m_aClients[Cid].m_PrevPredicted;
			if(length(Core.m_Pos) < 1.0f)
				Core.m_Pos = GameClient()->m_aClients[Cid].m_RenderPos;

			std::vector<vec2> Path;
			std::vector<bool> IsFreeze;
			Path.push_back(Core.m_Pos);
			IsFreeze.push_back(IsFreezeAt(Core.m_Pos));

			for(int t = 0; t < Ticks; ++t)
			{
				Core.m_Vel.y += Tune.m_Gravity;
				Core.m_Vel.x *= (Core.m_Colliding ? Tune.m_GroundFriction : Tune.m_AirFriction);
				Core.m_Pos += Core.m_Vel;
				Collision()->MovePoint(&Core.m_Pos, &Core.m_Vel, 0.5f, nullptr);
				Path.push_back(Core.m_Pos);
				IsFreeze.push_back(IsFreezeAt(Core.m_Pos));
			}

			const ColorRGBA LineColor = (Cid == LocalCid) ?
							    ColorRGBA(0.2f, 0.9f, 0.5f, Opacity) :
							    ColorRGBA(0.9f, 0.3f, 0.3f, Opacity * 0.8f);
			const bool UseFreezeCol = (Cid == LocalCid) ?
							  g_Config.m_ClArgonPlayerPredFreezeCol :
							  g_Config.m_ClArgonPlayerPredOthersFreezeCol;

			if(g_Config.m_ClArgonPlayerPredStyle == 0)
			{
				s_vLines.clear();
				for(size_t i = 0; i + 1 < Path.size(); ++i)
					s_vLines.emplace_back(Path[i], Path[i + 1]);

				Graphics()->LinesBegin();
				Graphics()->SetColor(LineColor);
				Graphics()->LinesDraw(s_vLines.data(), s_vLines.size());
				Graphics()->LinesEnd();

				if(UseFreezeCol)
				{
					s_vLines.clear();
					for(size_t i = 0; i + 1 < Path.size(); ++i)
					{
						if(IsFreeze[i] || IsFreeze[i + 1])
							s_vLines.emplace_back(Path[i], Path[i + 1]);
					}
					if(!s_vLines.empty())
					{
						Graphics()->LinesBegin();
						Graphics()->SetColor(ColorRGBA(0.1f, 0.7f, 1.0f, Opacity));
						Graphics()->LinesDraw(s_vLines.data(), s_vLines.size());
						Graphics()->LinesEnd();
					}
				}
			}
			else
			{
				Graphics()->QuadsBegin();
				for(size_t i = 0; i < Path.size(); i += 2)
				{
					ColorRGBA DotColor = (UseFreezeCol && IsFreeze[i]) ?
								     ColorRGBA(0.1f, 0.7f, 1.0f, Opacity) :
								     LineColor;
					Graphics()->SetColor(DotColor);
					IGraphics::CQuadItem Quad(Path[i].x - 2.0f, Path[i].y - 2.0f, 4.0f, 4.0f);
					Graphics()->QuadsDrawTL(&Quad, 1);
				}
				Graphics()->QuadsEnd();
			}

			if(g_Config.m_ClArgonPlayerPredRenderTee && !Path.empty())
			{
				vec2 EndPt = Path.back();
				const CTeeRenderInfo &TeeInfo = GameClient()->m_aClients[Cid].m_RenderInfo;
				RenderTools()->RenderTee(CAnimState::GetIdle(), &TeeInfo, EMOTE_NORMAL, vec2(1.0f, 0.0f), EndPt, Opacity * 0.5f);
			}
		}
	}

	// 7. Jet Ride & Hook Ride Visuals
	if((g_Config.m_ClArgonJetRide && g_Config.m_ClArgonJetRideRenderLine) ||
		(g_Config.m_ClArgonHookRide && g_Config.m_ClArgonHookRideRenderLine))
	{
		int LocalCid = GameClient()->m_aLocalIds[g_Config.m_ClDummy];
		if(LocalCid >= 0 && LocalCid < MAX_CLIENTS && GameClient()->m_Snap.m_aCharacters[LocalCid].m_Active)
		{
			vec2 Pos = GameClient()->m_aClients[LocalCid].m_RenderPos;
			vec2 Target = (g_Config.m_ClArgonJetRide) ? m_JetRidePos : m_HookRidePos;
			if(length(Target) > 1.0f)
			{
				s_vLines.clear();
				s_vLines.emplace_back(Pos, Target);
				Graphics()->LinesBegin();
				Graphics()->SetColor(ColorRGBA(1.0f, 0.8f, 0.2f, 0.7f));
				Graphics()->LinesDraw(s_vLines.data(), s_vLines.size());
				Graphics()->LinesEnd();

				float TeeSz = (g_Config.m_ClArgonJetRide) ? (float)g_Config.m_ClArgonJetRideTeeSize : (float)g_Config.m_ClArgonHookRideTeeSize;
				TeeSz = std::clamp(TeeSz, 10.0f, 64.0f);
				Graphics()->QuadsBegin();
				Graphics()->SetColor(ColorRGBA(1.0f, 0.8f, 0.2f, 0.35f));
				IGraphics::CQuadItem PreviewTee(Target.x - TeeSz * 0.5f, Target.y - TeeSz * 0.5f, TeeSz, TeeSz);
				Graphics()->QuadsDrawTL(&PreviewTee, 1);
				Graphics()->QuadsEnd();
			}
		}
	}

	// 8. Show Aim FOV Visualizer (sector / cone / circle for current weapon)
	if(g_Config.m_ClArgonShowAimFov)
	{
		int LocalCid = GameClient()->m_aLocalIds[g_Config.m_ClDummy];
		if(LocalCid >= 0 && LocalCid < MAX_CLIENTS && GameClient()->m_Snap.m_aCharacters[LocalCid].m_Active)
		{
			vec2 LocalPos = GameClient()->m_aClients[LocalCid].m_RenderPos;
			vec2 AimDir = GameClient()->m_Controls.m_aMousePos[g_Config.m_ClDummy];
			if(length(AimDir) < 0.001f)
				AimDir = vec2(1.0f, 0.0f);
			else
				AimDir = normalize(AimDir);

			int CurWeapon = GameClient()->m_Snap.m_aCharacters[LocalCid].m_Cur.m_Weapon;
			float Range = (float)g_Config.m_ClArgonAimbotGunRange;
			float FovDeg = (float)g_Config.m_ClArgonAimbotFov;

			switch(CurWeapon)
			{
			case WEAPON_HAMMER:
				Range = (float)g_Config.m_ClArgonAimbotHammerRange;
				FovDeg = (float)g_Config.m_ClArgonAimbotHammerFov;
				break;
			case WEAPON_GUN:
				Range = (float)g_Config.m_ClArgonAimbotGunRange;
				FovDeg = (float)g_Config.m_ClArgonAimbotGunFov;
				break;
			case WEAPON_SHOTGUN:
				Range = (float)g_Config.m_ClArgonAimbotShotgunRange;
				FovDeg = (float)g_Config.m_ClArgonAimbotShotgunFov;
				break;
			case WEAPON_GRENADE:
				Range = (float)g_Config.m_ClArgonAimbotGrenadeRange;
				FovDeg = (float)g_Config.m_ClArgonAimbotGrenadeFov;
				break;
			case WEAPON_LASER:
				Range = (float)g_Config.m_ClArgonAimbotLaserRange;
				FovDeg = (float)g_Config.m_ClArgonAimbotLaserFov;
				break;
			default:
				Range = (float)g_Config.m_ClArgonAimbotGunRange;
				FovDeg = (float)g_Config.m_ClArgonAimbotFov;
				break;
			}

			ColorRGBA FovCol = color_cast<ColorRGBA>(ColorHSLA(g_Config.m_ClArgonShowAimFovColor));
			ColorRGBA LineCol(FovCol.r, FovCol.g, FovCol.b, 0.75f);
			ColorRGBA FillCol(FovCol.r, FovCol.g, FovCol.b, 0.08f);

			s_vLines.clear();

			if(FovDeg >= 360.0f)
			{
				const int Segs = 36;
				const float Step = (2.0f * pi) / (float)Segs;
				vec2 PrevPt = LocalPos + vec2(Range, 0.0f);
				Graphics()->TextureClear();
				Graphics()->QuadsBegin();
				Graphics()->SetColor(FillCol);
				for(int s = 0; s < Segs; ++s)
				{
					float a = (float)(s + 1) * Step;
					vec2 NextPt = LocalPos + vec2(std::cos(a), std::sin(a)) * Range;
					s_vLines.emplace_back(PrevPt, NextPt);
					IGraphics::CFreeformItem Tri(LocalPos, LocalPos, NextPt, PrevPt);
					Graphics()->QuadsDrawFreeform(&Tri, 1);
					PrevPt = NextPt;
				}
				Graphics()->QuadsEnd();
			}
			else
			{
				float CenterAngle = angle(AimDir);
				float HalfAngle = (FovDeg * 0.5f) * (pi / 180.0f);
				float LeftAngle = CenterAngle - HalfAngle;
				float RightAngle = CenterAngle + HalfAngle;

				vec2 LeftEdge = LocalPos + vec2(std::cos(LeftAngle), std::sin(LeftAngle)) * Range;
				vec2 RightEdge = LocalPos + vec2(std::cos(RightAngle), std::sin(RightAngle)) * Range;

				s_vLines.emplace_back(LocalPos, LeftEdge);
				s_vLines.emplace_back(LocalPos, RightEdge);

				const int Segs = 20;
				const float Step = (FovDeg * (pi / 180.0f)) / (float)Segs;
				vec2 PrevArc = LeftEdge;

				Graphics()->TextureClear();
				Graphics()->QuadsBegin();
				Graphics()->SetColor(FillCol);
				for(int s = 1; s <= Segs; ++s)
				{
					float a = LeftAngle + (float)s * Step;
					vec2 NextArc = LocalPos + vec2(std::cos(a), std::sin(a)) * Range;
					s_vLines.emplace_back(PrevArc, NextArc);
					IGraphics::CFreeformItem Tri(LocalPos, LocalPos, NextArc, PrevArc);
					Graphics()->QuadsDrawFreeform(&Tri, 1);
					PrevArc = NextArc;
				}
				Graphics()->QuadsEnd();
			}

			if(!s_vLines.empty())
			{
				Graphics()->LinesBegin();
				Graphics()->SetColor(LineCol);
				Graphics()->LinesDraw(s_vLines.data(), s_vLines.size());
				Graphics()->LinesEnd();
			}
		}
	}

	// Detect air jumps across all active tees
	for(int i = 0; i < MAX_CLIENTS; ++i)
	{
		if(!GameClient()->m_Snap.m_aCharacters[i].m_Active)
		{
			m_aPrevJumped[i] = 0;
			continue;
		}
		int CurJumped = GameClient()->m_Snap.m_aCharacters[i].m_Cur.m_Jumped;
		if((CurJumped & 2) && !(m_aPrevJumped[i] & 2))
		{
			TriggerAirJumpRings(GameClient()->m_aClients[i].m_RenderPos + vec2(0.0f, 16.0f));
		}
		m_aPrevJumped[i] = CurJumped;
	}

	// Minecraft Target ESP holographic ring
	RenderTargetCircle();

	// Minecraft & CS:GO neon movement ribbon trail
	RenderMovementTrail();

	// Extended Cyber Visuals (World Space)
	RenderSoundEsp();
	RenderAirJumpRings();
	RenderLaserShockwaves();

	// Restore screen mapping after world space rendering
	Graphics()->MapScreen(SavedWorldPrevScreen);

	// CS:GO Skeet / Neverlose Offscreen ESP Arrows
	RenderOffscreenArrows();

	// Extended Cyber Visuals (Screen Space)
	RenderFreezeVignette();
	RenderSpeedometer();

	// 9. Module List Overlay
	if(g_Config.m_ClArgonModuleList)
	{
		CScreenRect SavedScreen = Graphics()->GetScreen();
		float ScreenHeight = 300.0f;
		float ScreenWidth = ScreenHeight * Graphics()->ScreenAspect();
		Graphics()->MapScreenToSize(ScreenWidth, ScreenHeight);

		std::vector<const char *> vActiveModules;
		if(g_Config.m_ClArgonAutoUnfreeze)
			vActiveModules.push_back("Auto Unfreeze");
		if(g_Config.m_ClArgonAutoAled)
			vActiveModules.push_back("Auto Aled");
		if(g_Config.m_ClArgonAvoidFreeze)
			vActiveModules.push_back("Avoid Freeze");
		if(g_Config.m_ClArgonRocketSave)
			vActiveModules.push_back("Rocket Save");
		if(g_Config.m_ClArgonKillOnFreeze)
			vActiveModules.push_back("Kill on Freeze");
		if(g_Config.m_ClArgonSafeWalk)
			vActiveModules.push_back("Safe Walk");
		if(g_Config.m_ClArgonMoonWalk)
			vActiveModules.push_back("Moon Walk");
		if(g_Config.m_ClArgonQuickStop)
			vActiveModules.push_back("Quick Stop");
		if(g_Config.m_ClArgonPixelWalk)
			vActiveModules.push_back("Pixel Walk");
		if(g_Config.m_ClArgonAutoJumpSave)
			vActiveModules.push_back("Auto Jump Save");
		if(g_Config.m_ClArgonAimbot)
			vActiveModules.push_back("Master Aimbot");
		if(g_Config.m_ClArgonAimbotSilent)
			vActiveModules.push_back("Silent Aim");
		if(g_Config.m_ClArgonGhostMove)
			vActiveModules.push_back("Ghost Move");
		if(g_Config.m_ClArgonHookClosest)
			vActiveModules.push_back("Hook Closest");
		if(g_Config.m_ClArgonAutoRehook)
			vActiveModules.push_back("Auto Rehook");
		if(g_Config.m_ClArgonBalanceBot)
			vActiveModules.push_back("Balance Bot");
		if(g_Config.m_ClArgonDummyBlocker)
			vActiveModules.push_back("Dummy Blocker");
		if(g_Config.m_ClArgonDummyFly)
			vActiveModules.push_back("Dummy Fly");
		if(g_Config.m_ClArgonJetRide)
			vActiveModules.push_back("Jet Ride");
		if(g_Config.m_ClArgonHookRide)
			vActiveModules.push_back("Hook Ride");
		if(g_Config.m_ClArgonAntiAfk)
			vActiveModules.push_back("Anti AFK");
		if(g_Config.m_ClArgonAutoVote)
			vActiveModules.push_back("Auto Vote");
		if(g_Config.m_ClArgonAutoReply)
			vActiveModules.push_back("Auto Reply");
		if(g_Config.m_ClArgonEmoteSpam)
			vActiveModules.push_back("Emote Spam");
		if(g_Config.m_ClArgonWeaponTraj)
			vActiveModules.push_back("Weapon Trajectory");
		if(g_Config.m_ClArgonBulletLine)
			vActiveModules.push_back("Bullet Line");
		if(g_Config.m_ClArgonPlayerPred)
			vActiveModules.push_back("Prediction");
		if(g_Config.m_ClArgonSoundEsp)
			vActiveModules.push_back("Sound ESP");
		if(g_Config.m_ClArgonSpeedometer)
			vActiveModules.push_back("Speedometer");
		if(g_Config.m_ClArgonAirJumpRings)
			vActiveModules.push_back("Air Jump Rings");
		if(g_Config.m_ClArgonLaserShockwave)
			vActiveModules.push_back("Laser Shockwaves");
		if(g_Config.m_ClArgonFreezeVignette)
			vActiveModules.push_back("Freeze Vignette");

		if(!vActiveModules.empty())
		{
			float ItemH = 13.0f;
			float FontSize = 8.0f;
			int Corner = g_Config.m_ClArgonModuleListCorner;
			bool IsRight = (Corner == 1 || Corner == 3);
			bool IsBottom = (Corner == 2 || Corner == 3);

			float CurY = IsBottom ? (ScreenHeight - 16.0f - vActiveModules.size() * ItemH) : 16.0f;

			for(const char *pMod : vActiveModules)
			{
				float Tw = TextRender()->TextWidth(FontSize, pMod, -1, -1.0f);
				float CurX = IsRight ? (ScreenWidth - 16.0f - Tw) : 16.0f;

				CUIRect ModRect;
				ModRect.x = CurX - 4.0f;
				ModRect.y = CurY;
				ModRect.w = Tw + 8.0f;
				ModRect.h = ItemH - 1.0f;
				ModRect.Draw(ColorRGBA(0.04f, 0.05f, 0.07f, 0.55f), IGraphics::CORNER_ALL, 3.0f);

				float Hue = (float)g_Config.m_ClArgonModuleListColor / 360.0f;
				ColorRGBA ModColor = color_cast<ColorRGBA>(ColorHSLA(Hue, 0.85f, 0.65f, 1.0f));

				TextRender()->TextColor(ModColor);
				TextRender()->Text(CurX, CurY + 1.0f, FontSize, pMod, -1.0f);
				CurY += ItemH;
			}
			TextRender()->TextColor(1.0f, 1.0f, 1.0f, 1.0f);
		}

		Graphics()->MapScreen(SavedScreen);
	}

	m_Tas.OnRender();
}

void CArgon::OnMessage(int Msg, void *pRawMsg)
{
	if(Msg == NETMSGTYPE_SV_KILLMSG)
	{
		const auto *pMsg = static_cast<const CNetMsg_Sv_KillMsg *>(pRawMsg);
		int LocalId = GameClient()->m_aLocalIds[g_Config.m_ClDummy];
		if(LocalId >= 0 && LocalId < MAX_CLIENTS)
		{
			if(pMsg->m_Killer == LocalId && pMsg->m_Victim != LocalId && g_Config.m_ClArgonKillSay && g_Config.m_ClArgonKillSayText[0] != '\0')
			{
				GameClient()->m_Chat.SendChatQueued(g_Config.m_ClArgonKillSayText);
			}
			if(pMsg->m_Victim == LocalId && g_Config.m_ClArgonDeathSay && g_Config.m_ClArgonDeathSayText[0] != '\0')
			{
				GameClient()->m_Chat.SendChatQueued(g_Config.m_ClArgonDeathSayText);
			}
		}
	}
	else if(Msg == NETMSGTYPE_SV_VOTESET)
	{
		if(g_Config.m_ClArgonAutoVote)
		{
			const auto *pVote = static_cast<const CNetMsg_Sv_VoteSet *>(pRawMsg);
			if(pVote->m_Timeout > 0)
			{
				int VoteVal = g_Config.m_ClArgonAutoVoteNo ? -1 : 1;
				if(g_Config.m_ClArgonAutoVoteDelay <= 0)
				{
					GameClient()->m_Voting.Vote(VoteVal);
					Notify(g_Config.m_ClArgonAutoVoteNo ? "Auto Voted: NO (F4)" : "Auto Voted: YES (F3)", ColorRGBA(0.3f, 0.9f, 0.4f, 1.0f));
				}
				else
				{
					m_PendingAutoVote = true;
					m_AutoVoteVal = VoteVal;
					m_AutoVoteTriggerTime = time_get() + (int64_t)g_Config.m_ClArgonAutoVoteDelay * time_freq() / 1000;
				}
			}
			else
			{
				m_PendingAutoVote = false;
			}
		}
	}
}

void CArgon::OnStateChange(int NewState, int OldState)
{
	if(NewState == IClient::STATE_OFFLINE)
	{
		m_AiNodeBridge.Shutdown();
		for(auto &State : m_aBridge)
			State = {};
	}
	if(NewState == IClient::STATE_ONLINE)
	{
		if(g_Config.m_ClArgonAutoTeam)
		{
			char aCmd[64];
			str_format(aCmd, sizeof(aCmd), "team %d", g_Config.m_ClArgonAutoTeamNum);
			Console()->ExecuteLine(aCmd, IConsole::CLIENT_ID_UNSPECIFIED);
		}
		if(g_Config.m_ClArgonJoinMessage && g_Config.m_ClArgonJoinMessageText[0] != '\0')
		{
			GameClient()->m_Chat.SendChatQueued(g_Config.m_ClArgonJoinMessageText);
		}
	}
}

void CArgon::OnChatMessage(int ClientId, int Team, const char *pLine, bool Highlighted)
{
	if(ClientId < 0 || ClientId >= MAX_CLIENTS)
		return;
	if(ClientId == GameClient()->m_aLocalIds[0] || ClientId == GameClient()->m_aLocalIds[1])
		return;

	int64_t Now = time_get();

	// 1. Auto Reply to Muted Players
	if(g_Config.m_ClArgonAutoReplyMuted && g_Config.m_ClArgonAutoReplyMutedText[0] != '\0')
	{
		bool IsMuted = GameClient()->m_aClients[ClientId].m_ChatIgnore || GameClient()->m_aClients[ClientId].m_Foe;
		if(IsMuted)
		{
			if(Now - m_LastAutoReplyTime >= (int64_t)g_Config.m_ClArgonAutoReplyCooldown * time_freq())
			{
				m_LastAutoReplyTime = Now;
				const char *pSenderName = GameClient()->m_aClients[ClientId].m_aName;
				char aBuf[256];
				if(Team == 3)
					str_format(aBuf, sizeof(aBuf), "/whisper %s %s", pSenderName, g_Config.m_ClArgonAutoReplyMutedText);
				else
					str_format(aBuf, sizeof(aBuf), "%s: %s", pSenderName, g_Config.m_ClArgonAutoReplyMutedText);
				GameClient()->m_Chat.SendChatQueued(aBuf);
				return;
			}
		}
	}

	if(!g_Config.m_ClArgonAutoReply)
		return;

	if(Now - m_LastAutoReplyTime < (int64_t)g_Config.m_ClArgonAutoReplyCooldown * time_freq())
		return;

	// Team == 3 is whisper receiving in DDNet protocol
	if(Team == 3 && g_Config.m_ClArgonAutoReplyWhispers && g_Config.m_ClArgonAutoReplyWhisperText[0] != '\0')
	{
		m_LastAutoReplyTime = Now;
		const char *pSenderName = GameClient()->m_aClients[ClientId].m_aName;
		char aBuf[256];
		str_format(aBuf, sizeof(aBuf), "/whisper %s %s", pSenderName, g_Config.m_ClArgonAutoReplyWhisperText);
		GameClient()->m_Chat.SendChatQueued(aBuf);
		return;
	}

	if(Highlighted && g_Config.m_ClArgonAutoReplyMentions && g_Config.m_ClArgonAutoReplyMentionText[0] != '\0')
	{
		m_LastAutoReplyTime = Now;
		GameClient()->m_Chat.SendChatQueued(g_Config.m_ClArgonAutoReplyMentionText);
	}
}

void CArgon::OnShutdown()
{
	m_AiNodeBridge.Shutdown();
}

void CArgon::HandleInputFeatures(CNetObj_PlayerInput *pInput, int DummyIndex)
{
	int ClientId = GameClient()->m_aLocalIds[DummyIndex];
	if(ClientId < 0 || ClientId >= MAX_CLIENTS || !GameClient()->m_Snap.m_aCharacters[ClientId].m_Active)
		return;

	const CCharacterCore &Char = GameClient()->m_aClients[ClientId].m_Predicted;
	int64_t Now = time_get();

	// 1. Kill on Freeze
	if(g_Config.m_ClArgonKillOnFreeze)
	{
		bool IsFrozen = false;
		GetPlayerFreezeState(ClientId, nullptr, &IsFrozen);
		if(IsFrozen)
		{
			m_aFreezeKillTimer[DummyIndex]++;
			int ElapsedMs = m_aFreezeKillTimer[DummyIndex] * 1000 / Client()->GameTickSpeed();
			if(ElapsedMs >= g_Config.m_ClArgonKillOnFreezeDelay)
			{
				m_aFreezeKillTimer[DummyIndex] = 0;
				if(DummyIndex == g_Config.m_ClDummy)
					GameClient()->SendKill();
				else
					SendDummyKill();
			}
		}
		else
		{
			m_aFreezeKillTimer[DummyIndex] = 0;
		}
	}

	// 2. Anti AFK
	if(g_Config.m_ClArgonAntiAfk)
	{
		int64_t IntervalTicks = (int64_t)g_Config.m_ClArgonAntiAfkInterval * time_freq() / 1000;
		if(Now - m_LastAfkActionTime > IntervalTicks)
		{
			m_LastAfkActionTime = Now;
			pInput->m_TargetX = (pInput->m_TargetX == 0) ? 100 : -pInput->m_TargetX;
		}
	}

	const bool IsGrounded = Collision()->CheckPoint(Char.m_Pos.x + 14.0f, Char.m_Pos.y + 19.0f) ||
				Collision()->CheckPoint(Char.m_Pos.x - 14.0f, Char.m_Pos.y + 19.0f);

	// 3. Safe Walk (Prevent stepping off edges or into freeze)
	if(g_Config.m_ClArgonSafeWalk && IsGrounded && pInput->m_Direction != 0)
	{
		vec2 ProbePos = Char.m_Pos + vec2(pInput->m_Direction * 18.0f, 24.0f);
		vec2 FrontPos = Char.m_Pos + vec2(pInput->m_Direction * 18.0f, 0.0f);
		if(!Collision()->CheckPoint(round_to_int(ProbePos.x), round_to_int(ProbePos.y)) || IsFreezeAt(FrontPos) || IsFreezeAt(ProbePos))
		{
			pInput->m_Direction = 0;
		}
	}

	// 4. Quick Stop (Instant horizontal brake)
	if(g_Config.m_ClArgonQuickStop && pInput->m_Direction == 0)
	{
		if(!g_Config.m_ClArgonQuickStopGroundOnly || IsGrounded)
		{
			if(Char.m_Vel.x > 0.4f)
				pInput->m_Direction = -1;
			else if(Char.m_Vel.x < -0.4f)
				pInput->m_Direction = 1;
		}
	}

	// 5. Pixel Walk (Micro-stepping)
	if(g_Config.m_ClArgonPixelWalk && pInput->m_Direction != 0)
	{
		m_PixelWalkTick++;
		int SpeedDiv = std::max(1, 60 / std::clamp(g_Config.m_ClArgonPixelWalkSpeed, 1, 50));
		if((m_PixelWalkTick % SpeedDiv) != 0)
			pInput->m_Direction = 0;
	}

	// 6. Moon Walk (Reverse animation facing)
	if(g_Config.m_ClArgonMoonWalk && pInput->m_Direction != 0)
	{
		pInput->m_TargetX = -pInput->m_Direction * 150;
	}

	// 7. Auto Jump Save (Save from falling into freeze)
	if(g_Config.m_ClArgonAutoJumpSave && Char.m_Vel.y > 0.5f && !IsGrounded)
	{
		bool FreezeBelow = false;
		for(float Dy = 24.0f; Dy <= 72.0f; Dy += 16.0f)
		{
			vec2 CheckPos = Char.m_Pos + vec2(Char.m_Vel.x * 2.0f, Dy);
			if(Collision()->CheckPoint(CheckPos))
				break;
			if(IsFreezeAt(CheckPos))
			{
				FreezeBelow = true;
				break;
			}
		}
		if(FreezeBelow)
		{
			pInput->m_Jump = 1;
		}
	}

	// 8. Ghost Move (Erratic jitter / oscillation)
	if(g_Config.m_ClArgonGhostMove)
	{
		m_GhostMoveTick++;
		int Speed = std::clamp(g_Config.m_ClArgonGhostMoveSpeed, 1, 50);
		int Period = std::max(2, std::clamp(g_Config.m_ClArgonGhostMoveRadius, 2, 100) / std::max(1, Speed / 5));
		if(g_Config.m_ClArgonGhostMoveMode == 1)
		{
			if(g_Config.m_ClArgonGhostMoveDir)
				pInput->m_Direction = ((m_GhostMoveTick / Period) & 1) ? 1 : -1;
			if(g_Config.m_ClArgonGhostMoveJump && (m_GhostMoveTick % (Period * 2) == 0))
				pInput->m_Jump = 1;
			if(g_Config.m_ClArgonGhostMoveHook && (m_GhostMoveTick % (Period * 3) == 0))
				pInput->m_Hook = 1;
		}
		else
		{
			if(g_Config.m_ClArgonGhostMoveDir && ((m_GhostMoveTick * Speed / 10) % 3 == 0))
				pInput->m_Direction = ((m_GhostMoveTick * Speed / 10) % 6 == 0) ? -1 : 1;
			if(g_Config.m_ClArgonGhostMoveJump && ((m_GhostMoveTick * Speed / 10) % 5 == 0))
				pInput->m_Jump = 1;
			if(g_Config.m_ClArgonGhostMoveHook && ((m_GhostMoveTick * Speed / 10) % 7 == 0))
				pInput->m_Hook = 1;
		}
	}

	// 9. Hook Closest Player
	if(g_Config.m_ClArgonHookClosest && !m_aAimbotLocked[DummyIndex])
	{
		int64_t DelayTicks = (int64_t)g_Config.m_ClArgonHookClosestDelay * time_freq() / 1000;
		bool DelayReady = (DelayTicks <= 0) || (Now - m_LastHookClosestTime >= DelayTicks) || (Char.m_HookState == HOOK_GRABBED);
		float ClosestDist = std::min((float)g_Config.m_ClArgonHookClosestRadius, 380.0f);
		int ClosestCid = -1;
		for(int i = 0; i < MAX_CLIENTS; ++i)
		{
			if(i == ClientId || !GameClient()->m_Snap.m_aCharacters[i].m_Active)
				continue;
			if(GameClient()->m_aClients[i].m_Team == TEAM_SPECTATORS)
				continue;
			if(g_Config.m_ClArgonHookClosestIgnoreFriends && (GameClient()->m_aClients[i].m_Friend || IsTeamPlayer(i)))
				continue;
			const CCharacterCore &TargetChar = GameClient()->m_aClients[i].m_Predicted;
			if(g_Config.m_ClArgonHookClosestFilterUnhookable && (TargetChar.m_Solo || TargetChar.m_HookHitDisabled || Char.m_HookHitDisabled))
				continue;
			vec2 TargetPos = TargetChar.m_Pos;
			float d = distance(Char.m_Pos, TargetPos);
			if(d < ClosestDist && Collision()->IntersectLineTeleHook(Char.m_Pos, TargetPos, nullptr, nullptr) == 0)
			{
				ClosestDist = d;
				ClosestCid = i;
			}
		}
		if(ClosestCid >= 0 && DelayReady)
		{
			const CCharacterCore &T = GameClient()->m_aClients[ClosestCid].m_Predicted;
			vec2 Pred = PredictIntercept(Char.m_Pos, T.m_Pos, T.m_Vel, 80.0f);
			vec2 Diff = Pred - Char.m_Pos;
			if(length(Diff) > 1.0f)
			{
				vec2 Aim = normalize(Diff) * 250.0f;
				pInput->m_TargetX = round_to_int(Aim.x);
				pInput->m_TargetY = round_to_int(Aim.y);
				pInput->m_Hook = 1;
				if(Char.m_HookState == HOOK_IDLE)
					m_LastHookClosestTime = Now;
			}
		}
	}

	// 10. Auto Rehook (Infinite hook latch)
	if(g_Config.m_ClArgonAutoRehook)
	{
		int Hooked = Char.HookedPlayer();
		if(Hooked >= 0 && Hooked < MAX_CLIENTS && GameClient()->m_Snap.m_aCharacters[Hooked].m_Active && Char.m_HookState == HOOK_GRABBED)
		{
			vec2 TargetPos = GameClient()->m_aClients[Hooked].m_Predicted.m_Pos;
			float d = distance(Char.m_Pos, TargetPos);
			if(d <= (float)g_Config.m_ClArgonAutoRehookDist)
			{
				m_aHookTicks[DummyIndex]++;
				int ResetAt = (g_Config.m_ClArgonAutoRehookMode == 1) ? 20 : 52;
				if(m_aHookTicks[DummyIndex] >= ResetAt)
				{
					pInput->m_Hook = 0;
					m_aHookTicks[DummyIndex] = 0;
				}
				else
				{
					vec2 Diff = TargetPos - Char.m_Pos;
					if(length(Diff) > 1.0f)
					{
						vec2 Aim = normalize(Diff) * 250.0f;
						pInput->m_TargetX = round_to_int(Aim.x);
						pInput->m_TargetY = round_to_int(Aim.y);
					}
					pInput->m_Hook = 1;
				}
			}
		}
		else
		{
			m_aHookTicks[DummyIndex] = 0;
		}
	}

	// 11. Balance Bot (Maintain distance from closest target)
	if(g_Config.m_ClArgonBalanceBot)
	{
		float BestDist = (float)g_Config.m_ClArgonBalanceBotRange;
		int BestCid = -1;
		for(int i = 0; i < MAX_CLIENTS; ++i)
		{
			if(i == ClientId || !GameClient()->m_Snap.m_aCharacters[i].m_Active)
				continue;
			vec2 TargetPos = GameClient()->m_aClients[i].m_RenderPos;
			float Dy = TargetPos.y - Char.m_Pos.y;
			if(!g_Config.m_ClArgonBalanceBotBelow && Dy > 20.0f)
				continue;
			if(!g_Config.m_ClArgonBalanceBotAbove && Dy < -20.0f)
				continue;
			float d = distance(Char.m_Pos, TargetPos);
			if(d < BestDist)
			{
				BestDist = d;
				BestCid = i;
			}
		}
		if(BestCid >= 0)
		{
			vec2 TargetPos = GameClient()->m_aClients[BestCid].m_RenderPos;
			float DesiredX = TargetPos.x + (float)g_Config.m_ClArgonBalanceBotOffset;
			if(Char.m_Pos.x < DesiredX - 6.0f)
				pInput->m_Direction = 1;
			else if(Char.m_Pos.x > DesiredX + 6.0f)
				pInput->m_Direction = -1;
			else
				pInput->m_Direction = 0;
		}
	}

	// 12. Emote Spam
	if(g_Config.m_ClArgonEmoteSpam)
	{
		int64_t IntervalTicks = (int64_t)g_Config.m_ClArgonEmoteSpamInterval * time_freq() / 1000;
		if(Now - m_LastEmoteTime > IntervalTicks)
		{
			m_LastEmoteTime = Now;
			int EmoteId = g_Config.m_ClArgonEmoteSpamRandom ? (rand() % 16) : g_Config.m_ClArgonEmoteSpamEmoticon;
			GameClient()->m_Emoticon.Emote(EmoteId);
		}
	}

	// 13. Auto Kick Polls
	if(g_Config.m_ClArgonAutoKick)
	{
		if(Now - m_LastKickVoteTime > time_freq() * 20)
		{
			m_LastKickVoteTime = Now;
			int Target = g_Config.m_ClArgonAutoKickSpecific ? g_Config.m_ClArgonAutoKickTargetId : (rand() % MAX_CLIENTS);
			if(Target >= 0 && Target < MAX_CLIENTS && GameClient()->m_aClients[Target].m_Active && Target != ClientId)
			{
				const char *pReason = g_Config.m_ClArgonAutoKickReason[0] ? g_Config.m_ClArgonAutoKickReason : "AFK / Inactive";
				GameClient()->m_Voting.CallvoteKick(Target, pReason);
			}
		}
	}

	// 14. Jet Ride & Hook Ride Autopilots
	if(g_Config.m_ClArgonJetRide || g_Config.m_ClArgonHookRide)
	{
		vec2 Target = (g_Config.m_ClArgonJetRide) ? m_JetRidePos : m_HookRidePos;
		vec2 Delta;
		if(length(Target) < 1.0f)
		{
			vec2 Mouse = GameClient()->m_Controls.m_aMousePos[DummyIndex];
			Delta = (length(Mouse) > 4.0f) ? Mouse : vec2(100.0f, -100.0f);
		}
		else
		{
			Delta = Target - Char.m_Pos;
		}

		vec2 Aim = (length(Delta) > 1.0f) ? (normalize(Delta) * 250.0f) : vec2(250.0f, 0.0f);
		pInput->m_TargetX = round_to_int(Aim.x);
		pInput->m_TargetY = round_to_int(Aim.y);

		if(Delta.x > 16.0f)
			pInput->m_Direction = 1;
		else if(Delta.x < -16.0f)
			pInput->m_Direction = -1;

		if(g_Config.m_ClArgonJetRide)
		{
			static int s_JetFire = 0;
			int JetPeriod = std::max(2, 6 - std::clamp(g_Config.m_ClArgonJetRideSpeed, 1, 50) / 10);
			s_JetFire = (s_JetFire + 1) % JetPeriod;
			pInput->m_WantedWeapon = WEAPON_GUN + 1;
			if(s_JetFire == 0 || Char.m_Vel.y > 0.5f)
				pInput->m_Fire = (pInput->m_Fire + 1) | 1;
			else if((pInput->m_Fire & 1) != 0)
				pInput->m_Fire = (pInput->m_Fire + 1) & ~1;
			pInput->m_Jump = (Char.m_Vel.y > 1.5f) ? 1 : 0;
		}
		if(g_Config.m_ClArgonHookRide)
		{
			int HookCycle = std::max(12, 65 - std::clamp(g_Config.m_ClArgonHookRideSpeed, 1, 50));
			static int s_HookRideTick = 0;
			s_HookRideTick = (s_HookRideTick + 1) % HookCycle;
			pInput->m_Hook = (s_HookRideTick < HookCycle - 2) ? 1 : 0;
		}
	}

	// 15. Dummy Fly (Physics-synchronized Muxa / DeepFly engine)
	if(g_Config.m_ClArgonDummyFly)
	{
		int OtherIndex = !DummyIndex;
		int OtherCid = GameClient()->m_aLocalIds[OtherIndex];
		if(OtherCid >= 0 && OtherCid < MAX_CLIENTS && GameClient()->m_Snap.m_aCharacters[OtherCid].m_Active)
		{
			const CCharacterCore &OtherChar = GameClient()->m_aClients[OtherCid].m_Predicted;
			vec2 Diff = OtherChar.m_Pos - Char.m_Pos;
			float Dist = length(Diff);
			m_DummyFlyTick++;

			int FlyMode = g_Config.m_ClArgonDummyFlyMode; // 0=Hook, 1=Hammer, 2=Both (DeepFly)
			vec2 AimNorm = (Dist > 1.0f) ? (Diff / Dist) : vec2(0.0f, -1.0f);

			// Emergency unfreeze if partner is frozen (honors m_ClArgonDummyFlyHitFrozen)
			bool OtherFrozen = (OtherChar.m_FreezeStart > 0 || OtherChar.m_IsInFreeze || OtherChar.m_DeepFrozen || IsFreezeAt(OtherChar.m_Pos));
			if(OtherFrozen && g_Config.m_ClArgonDummyFlyHitFrozen && Dist < 95.0f && !Char.m_HammerHitDisabled)
			{
				pInput->m_WantedWeapon = WEAPON_HAMMER + 1;
				pInput->m_TargetX = round_to_int(AimNorm.x * 200.0f);
				pInput->m_TargetY = round_to_int(AimNorm.y * 200.0f);
				pInput->m_Fire = (pInput->m_Fire + 1) | 1;
				pInput->m_Hook = 0;
			}
			else
			{
				pInput->m_TargetX = round_to_int(AimNorm.x * 200.0f);
				pInput->m_TargetY = round_to_int(AimNorm.y * 200.0f);

				bool ReadyToHammer = (Dist <= 58.0f) && (FlyMode == 1 || FlyMode == 2) && !Char.m_HammerHitDisabled;
				if(ReadyToHammer)
				{
					pInput->m_WantedWeapon = WEAPON_HAMMER + 1;
					vec2 SwingDir = normalize(vec2(Diff.x, Diff.y < 0.0f ? Diff.y : -80.0f));
					pInput->m_TargetX = round_to_int(SwingDir.x * 200.0f);
					pInput->m_TargetY = round_to_int(SwingDir.y * 200.0f);
					pInput->m_Fire = (pInput->m_Fire + 1) | 1;
					pInput->m_Hook = 0;
					if(Char.m_Vel.y > 1.0f)
						pInput->m_Jump = 1;
				}
				else if(FlyMode == 0 || FlyMode == 2)
				{
					if((pInput->m_Fire & 1) != 0)
						pInput->m_Fire = (pInput->m_Fire + 1) & ~1;
					pInput->m_Hook = 1;
					if(Char.m_Vel.y > 1.5f || OtherChar.m_Vel.y > 1.5f)
						pInput->m_Jump = 1;
				}
			}
		}
	}
}

void CArgon::ConKeyDummyBlocker(IConsole::IResult *pResult, void *pUserData)
{
	if(pResult->GetInteger(0))
	{
		ConDummyBlocker(pResult, pUserData);
	}
}

void CArgon::ConDummyBlocker(IConsole::IResult *pResult, void *pUserData)
{
	auto *pThis = static_cast<CArgon *>(pUserData);
	g_Config.m_ClArgonDummyBlocker ^= 1;
	char aBuf[64];
	str_format(aBuf, sizeof(aBuf), "Dummy Blocker / Defender: %s", g_Config.m_ClArgonDummyBlocker ? "ENABLED" : "DISABLED");
	pThis->Notify(aBuf, g_Config.m_ClArgonDummyBlocker ? ColorRGBA(0.4f, 1.0f, 0.4f, 1.0f) : ColorRGBA(1.0f, 0.4f, 0.4f, 1.0f));
}

vec2 CArgon::FindClosestFreeze(vec2 AroundPos, float MaxDistTiles)
{
	if(!CollisionIsValid())
		return AroundPos;

	int CenterX = round_to_int(AroundPos.x) / 32;
	int CenterY = round_to_int(AroundPos.y) / 32;
	int MapW = Collision()->GetWidth();
	int MapH = Collision()->GetHeight();
	int MaxR = (int)MaxDistTiles;

	vec2 BestFreeze = AroundPos;
	float BestDist = 1e9f;

	for(int dy = -MaxR; dy <= MaxR; ++dy)
	{
		for(int dx = -MaxR; dx <= MaxR; ++dx)
		{
			int tx = CenterX + dx;
			int ty = CenterY + dy;
			if(tx >= 0 && tx < MapW && ty >= 0 && ty < MapH)
			{
				int Index = ty * MapW + tx;
				if(IsFreezeTile(Index))
				{
					vec2 TileCenter(tx * 32.0f + 16.0f, ty * 32.0f + 16.0f);
					float d = distance(AroundPos, TileCenter);
					if(d < BestDist)
					{
						BestDist = d;
						BestFreeze = TileCenter;
					}
				}
			}
		}
	}
	return BestFreeze;
}

#include <queue>

bool CArgon::FindPathAStar(vec2 StartPos, vec2 EndPos, std::vector<vec2> &vOutPath)
{
	vOutPath.clear();
	if(!CollisionIsValid())
		return false;

	const int MapW = Collision()->GetWidth();
	const int MapH = Collision()->GetHeight();
	if(MapW <= 0 || MapH <= 0)
		return false;

	int StartX = std::clamp(round_to_int(StartPos.x) / 32, 0, MapW - 1);
	int StartY = std::clamp(round_to_int(StartPos.y) / 32, 0, MapH - 1);
	int GoalX = std::clamp(round_to_int(EndPos.x) / 32, 0, MapW - 1);
	int GoalY = std::clamp(round_to_int(EndPos.y) / 32, 0, MapH - 1);

	if(StartX == GoalX && StartY == GoalY)
	{
		vOutPath.push_back(EndPos);
		return true;
	}

	// Quick line of sight check: direct straight line has no solids and no freeze
	vec2 ColTile, ColHit;
	if(!Collision()->IntersectLine(StartPos, EndPos, &ColTile, &ColHit) && !CheckFreezePath(StartPos, EndPos))
	{
		vOutPath.push_back(EndPos);
		return true;
	}

	auto IsPassable = [&](int x, int y) -> bool {
		if(x < 0 || x >= MapW || y < 0 || y >= MapH)
			return false;
		int Idx = y * MapW + x;
		// Must not be solid collision
		if(Collision()->CheckPoint(x * 32 + 16, y * 32 + 16))
			return false;
		// Tee headroom
		if(y > 0 && Collision()->CheckPoint(x * 32 + 16, (y - 1) * 32 + 16))
			return false;
		// MUST NOT BE FREEZE
		if(IsFreezeTile(Idx))
			return false;
		if(y > 0 && IsFreezeTile((y - 1) * MapW + x))
			return false;
		return true;
	};

	int MinX = std::max(0, std::min(StartX, GoalX) - 18);
	int MaxX = std::min(MapW - 1, std::max(StartX, GoalX) + 18);
	int MinY = std::max(0, std::min(StartY, GoalY) - 18);
	int MaxY = std::min(MapH - 1, std::max(StartY, GoalY) + 18);

	int BoxW = MaxX - MinX + 1;
	int BoxH = MaxY - MinY + 1;
	int BoxSize = BoxW * BoxH;

	std::vector<float> vBestG(BoxSize, 1e9f);
	std::vector<int> vParent(BoxSize, -1);
	std::vector<bool> vClosed(BoxSize, false);

	auto CoordToIdx = [&](int x, int y) -> int {
		return (y - MinY) * BoxW + (x - MinX);
	};

	auto Heuristic = [&](int x, int y) -> float {
		float dx = (float)std::abs(x - GoalX);
		float dy = (float)std::abs(y - GoalY);
		return std::max(dx, dy) + 0.414f * std::min(dx, dy);
	};

	typedef std::pair<float, std::pair<int, int>> PQElement;
	std::priority_queue<PQElement, std::vector<PQElement>, std::greater<PQElement>> OpenSet;

	int StartBoxIdx = CoordToIdx(StartX, StartY);
	vBestG[StartBoxIdx] = 0.0f;
	OpenSet.push({Heuristic(StartX, StartY), {StartX, StartY}});

	int FoundGoalBoxIdx = -1;
	int Expansions = 0;
	constexpr int MaxExpansions = 600;

	const int dX[] = {-1, 1, 0, 0, -1, 1, -1, 1};
	const int dY[] = {0, 0, -1, 1, -1, -1, 1, 1};
	const float MoveCost[] = {1.0f, 1.0f, 1.0f, 1.0f, 1.414f, 1.414f, 1.414f, 1.414f};

	while(!OpenSet.empty() && Expansions < MaxExpansions)
	{
		auto TopElem = OpenSet.top();
		OpenSet.pop();
		int CurX = TopElem.second.first;
		int CurY = TopElem.second.second;
		int CurBoxIdx = CoordToIdx(CurX, CurY);

		if(vClosed[CurBoxIdx])
			continue;
		vClosed[CurBoxIdx] = true;
		Expansions++;

		if(CurX == GoalX && CurY == GoalY)
		{
			FoundGoalBoxIdx = CurBoxIdx;
			break;
		}

		for(int i = 0; i < 8; ++i)
		{
			int Nx = CurX + dX[i];
			int Ny = CurY + dY[i];

			if(Nx < MinX || Nx > MaxX || Ny < MinY || Ny > MaxY)
				continue;

			if(!IsPassable(Nx, Ny))
				continue;

			// Corner cutting prevention for diagonal movement
			if(i >= 4)
			{
				if(!IsPassable(CurX + dX[i], CurY) || !IsPassable(CurX, CurY + dY[i]))
					continue;
			}

			int NextBoxIdx = CoordToIdx(Nx, Ny);
			if(vClosed[NextBoxIdx])
				continue;

			float TentativeG = vBestG[CurBoxIdx] + MoveCost[i];
			if(TentativeG < vBestG[NextBoxIdx])
			{
				vBestG[NextBoxIdx] = TentativeG;
				vParent[NextBoxIdx] = CurBoxIdx;
				float H = Heuristic(Nx, Ny);
				OpenSet.push({TentativeG + H, {Nx, Ny}});
			}
		}
	}

	if(FoundGoalBoxIdx == -1)
	{
		// No path found (wall blocked, no path around freeze, etc.)
		return false;
	}

	// Reconstruct path
	std::vector<vec2> vRawPath;
	int TraceIdx = FoundGoalBoxIdx;
	while(TraceIdx != -1)
	{
		int Ty = MinY + TraceIdx / BoxW;
		int Tx = MinX + TraceIdx % BoxW;
		vRawPath.push_back(vec2(Tx * 32.0f + 16.0f, Ty * 32.0f + 16.0f));
		TraceIdx = vParent[TraceIdx];
	}

	std::reverse(vRawPath.begin(), vRawPath.end());
	if(vRawPath.empty())
		return false;

	vRawPath[0] = StartPos;
	vRawPath.back() = EndPos;

	// Waypoint string-pulling / smoothing
	vOutPath.clear();
	vOutPath.push_back(vRawPath[0]);

	size_t CurrentIdx = 0;
	while(CurrentIdx < vRawPath.size() - 1)
	{
		size_t FurthestIdx = CurrentIdx + 1;
		for(size_t j = vRawPath.size() - 1; j > CurrentIdx + 1; --j)
		{
			vec2 From = vRawPath[CurrentIdx];
			vec2 To = vRawPath[j];
			if(!Collision()->IntersectLine(From, To, nullptr, nullptr) && !CheckFreezePath(From, To))
			{
				FurthestIdx = j;
				break;
			}
		}
		vOutPath.push_back(vRawPath[FurthestIdx]);
		CurrentIdx = FurthestIdx;
	}

	return !vOutPath.empty();
}

bool CArgon::ExecuteBlockerBot(CNetObj_PlayerInput *pInput, int ClientId, int GuardClientId, bool IsDummy)
{
	if(Client()->State() != IClient::STATE_ONLINE || !CollisionIsValid())
		return false;

	if(ClientId < 0 || ClientId >= MAX_CLIENTS)
		return false;

	const CCharacterCore &BotChar = GameClient()->m_aClients[ClientId].m_Predicted;
	const int Slot = IsDummy ? 1 : 0;
	const int Conn = g_Config.m_ClDummy ^ Slot;

	const bool HasPartner = (GuardClientId >= 0 && GuardClientId < MAX_CLIENTS && GuardClientId != ClientId &&
				 GameClient()->m_Snap.m_aCharacters[GuardClientId].m_Active &&
				 GameClient()->m_aClients[GuardClientId].m_Team != TEAM_SPECTATORS);
	const CCharacterCore &PartnerChar = HasPartner ? GameClient()->m_aClients[GuardClientId].m_Predicted : BotChar;

	const int GameTickNow = Client()->GameTick(g_Config.m_ClDummy);
	// Both packets are sent for the same predicted tick, including after a dummy swap.
	const int CurTick = Client()->PredGameTick(g_Config.m_ClDummy);
	if(m_aAiClientId[Slot] != ClientId)
	{
		m_aAiClientId[Slot] = ClientId;
		m_aLastAiTick[Slot] = -1;
		m_aLastAiActive[Slot] = false;
		m_aAiSentHistory[Slot].clear();
		m_aAiPlanner[Slot].ResetCombatOnly();
		const auto &Prev = m_aBridge[Conn];
		const bool Resume = Prev.m_OwnId == ClientId && !Prev.m_Applied.empty();
		m_aPrevAiInput[Slot] = Resume ? Prev.m_Applied.back().m_Input : *pInput;
		if(!Resume)
			m_aBridgeFireRevision[Conn] = 0;
	}
	const int64_t NowTime = time_get();
	const int64_t Freq = time_freq();

	// Reuse the exact input for repeated calls within one predicted tick.
	if(CurTick == m_aLastAiTick[Slot])
	{
		if(m_aLastAiActive[Slot])
		{
			*pInput = m_aLastAiOut[Slot];
			return true;
		}
		return false;
	}
	m_aLastAiTick[Slot] = CurTick;
	m_aLastAiActive[Slot] = false;

	auto CommitOut = [&](const CNetObj_PlayerInput &Out) -> bool {
		*pInput = Out;
		pInput->m_Fire &= INPUT_STATE_MASK;
		m_aPrevAiInput[Slot] = *pInput;
		m_aLastAiOut[Slot] = *pInput;
		m_aLastAiActive[Slot] = true;
		m_aAiSentHistory[Slot].push_back(*pInput);
		if(m_aAiSentHistory[Slot].size() > 6)
			m_aAiSentHistory[Slot].erase(m_aAiSentHistory[Slot].begin());
		return true;
	};

	// Ensure AI fields & WB geometry are initialized ONCE per map so IsInTransitZone/WB checks work on bridge ticks too.
	if(!m_aAiPlanner[Slot].IsMapLoadedFor(Collision()))
	{
		const char *pMap = Client()->ServerInfo().m_aMap;
		m_aAiPlanner[Slot].OnMapLoad(Collision(), (pMap && pMap[0]) ? pMap : m_aCurrentMap);
	}

	// The Node planner works asynchronously on server snapshots.
	const bool Started = m_AiNodeBridge.EnsureStarted();
	m_AiNodeBridge.Poll();
	auto &State = m_aBridge[Conn];
	const bool OwnView = State.m_OwnId == ClientId;
	if(OwnView && m_AiNodeBridge.ConsumeKillRequest(Conn) && g_Config.m_ClArgonAiAutoRespawn)
	{
		CNetMsg_Cl_Kill Msg;
		Client()->SendPackMsg(Conn, &Msg, MSGFLAG_VITAL);
	}
	std::string BridgeSay;
	while(OwnView && m_AiNodeBridge.ConsumeSayRequest(Conn, BridgeSay))
	{
		if(BridgeSay == "/showall 1" || (BridgeSay == "/kill" && g_Config.m_ClArgonAiAutoRespawn))
		{
			CNetMsg_Cl_Say Msg;
			Msg.m_Team = 0;
			Msg.m_pMessage = BridgeSay.c_str();
			Client()->SendPackMsg(Conn, &Msg, MSGFLAG_VITAL);
		}
	}

	CNetObj_PlayerInput PrevIn = m_aPrevAiInput[Slot];
	// Fire is a six-bit edge counter. Zero is a valid wrap, not an uninitialized state.
	const SBridgeInput &BIn = m_AiNodeBridge.GetInput(Conn);
	if(OwnView && m_AiNodeBridge.HasFreshInput(Conn, 350) && BIn.m_OwnId == ClientId &&
		BIn.m_Tick <= State.m_Tick && State.m_Tick - BIn.m_Tick <= 18)
	{
		CNetObj_PlayerInput Out = PrevIn;
		Out.m_Direction = std::clamp(BIn.m_Dir, -1, 1);
		Out.m_Jump = BIn.m_Jump != 0;
		Out.m_Hook = BIn.m_Hook != 0;
		Out.m_TargetX = (BIn.m_TargetX == 0 && BIn.m_TargetY == 0) ? 1 : BIn.m_TargetX;
		Out.m_TargetY = BIn.m_TargetY;
		Out.m_WantedWeapon = std::clamp(BIn.m_WantedWeapon, 0, (int)NUM_WEAPONS);
		Out.m_PlayerFlags = BIn.m_PlayerFlags;

		const bool First = m_aBridgeFireRevision[Conn] != BIn.m_Revision;
		const int Delta = First ? (BIn.m_Fire & 1) : ((BIn.m_Fire - m_aLastBridgeFire[Conn]) & INPUT_STATE_MASK);
		Out.m_Fire = PrevIn.m_Fire;
		if(First && (Out.m_Fire & 1))
			++Out.m_Fire;
		Out.m_Fire = (Out.m_Fire + Delta) & INPUT_STATE_MASK;
		m_aLastBridgeFire[Conn] = BIn.m_Fire;
		m_aBridgeFireRevision[Conn] = BIn.m_Revision;
		if(State.m_LastDecision != BIn.m_Tick)
		{
			State.m_LastDecision = BIn.m_Tick;
			State.m_ExtraTicks = std::clamp(State.m_Tick - BIn.m_Tick - 1, 0, 1);
		}
		if(m_aAiHammerHelperNeedRelease[Slot])
		{
			Out.m_Fire = (Out.m_Fire + (Out.m_Fire & 1)) & INPUT_STATE_MASK;
			m_aAiHammerHelperNeedRelease[Slot] = false;
		}
		if(m_aAiHammerHelperCd[Slot] > 0)
			--m_aAiHammerHelperCd[Slot];
		if(g_Config.m_ClArgonAiExperimental && g_Config.m_ClArgonAiHammerHelper && HasPartner && CollisionIsValid() &&
			BotChar.m_FreezeStart <= 0 && !BotChar.m_IsInFreeze && !BotChar.m_DeepFrozen &&
			!IsFreezeAt(BotChar.m_Pos) && !PartnerChar.m_DeepFrozen && distance(BotChar.m_Pos, PartnerChar.m_Pos) <= 380.0f)
		{
			const bool PartnerInFreeze = (PartnerChar.m_FreezeStart > 0 || PartnerChar.m_IsInFreeze || IsFreezeAt(PartnerChar.m_Pos));
			ArgonAvoidFreeze::SCoopAledPlan Plan;
			if(ArgonAvoidFreeze::PlanCoopAledRescue(
				   Collision(),
				   &GameClient()->m_Teams,
				   GameClient()->m_PredictedWorld.Switchers(),
				   BotChar,
				   PartnerChar,
				   PartnerInFreeze,
				   false,
				   true,
				   m_aAiHammerHelperCd[Slot],
				   g_Config.m_SvNoWeakHook != 0,
				   &Plan))
			{
				if(ApplyCoopAledPlan(Plan, &Out, &m_aAiHammerHelperCd[Slot], &m_aAiHammerHelperNeedRelease[Slot]))
					Out = m_aAiPlanner[Slot].Guard(Collision(), BotChar.m_Tuning, BotChar, Out, PrevIn);
			}
		}

		// Never run manual ClArgonAvoidFreeze airbag on top of ddnet-ai bridge inputs (it breaks tube swings & planner lines).
		if(false && g_Config.m_ClArgonAvoidFreeze && !BIn.m_InFight && CollisionIsValid() &&
			BotChar.m_FreezeStart <= 0 && !BotChar.m_IsInFreeze && !BotChar.m_DeepFrozen && !IsFreezeAt(BotChar.m_Pos))
		{
			auto &World = GameClient()->m_PredictedWorld;
			const auto &vSw = World.Switchers();
			const bool NoWeak = GameClient()->m_GameInfo.m_NoWeakHookAndBounce || (g_Config.m_SvNoWeakHook != 0);
			bool HasEnemyPuller = false;
			vec2 EnemyPullerPos(0.0f, 0.0f);

			const bool PlayerHook = BotChar.m_HookState == HOOK_GRABBED && BotChar.HookedPlayer() >= 0;
			const bool Launch = Out.m_Hook && (BotChar.m_HookState == HOOK_IDLE || BotChar.m_HookState == HOOK_FLYING);
			CArgonHookAvoid Avoid(Collision(), &GameClient()->m_Teams, ClientId, NoWeak, CurTick);
			const vec2 Origin = BotChar.m_HookState == HOOK_FLYING ? BotChar.m_HookPos : BotChar.m_Pos;
			const vec2 RawAim = vec2((float)Out.m_TargetX, (float)Out.m_TargetY);
			const vec2 Aim = BotChar.m_HookState == HOOK_FLYING ? BotChar.m_HookDir : (length(RawAim) > 0.001f ? normalize(RawAim) : vec2(1.0f, 0.0f));
			const vec2 End = Origin + Aim * BotChar.m_Tuning.m_HookLength;

			bool HasNearbyEnemy = false;
			int ClosestEnemyId = -1;
			float ClosestEnemyDist = 1e9f;
			for(int Id = 0; Id < MAX_CLIENTS; ++Id)
			{
				if(Id == ClientId || !GameClient()->m_Snap.m_aCharacters[Id].m_Active)
					continue;
				if(HasPartner && Id == GuardClientId)
					continue;
				const CCharacterCore &Other = GameClient()->m_aClients[Id].m_Predicted;
				const float D = distance(Other.m_Pos, BotChar.m_Pos);
				if(D < ClosestEnemyDist)
				{
					ClosestEnemyDist = D;
					ClosestEnemyId = Id;
				}
				if(D <= 240.0f)
					HasNearbyEnemy = true;
				if(Other.HookedPlayer() == ClientId)
				{
					HasEnemyPuller = true;
					EnemyPullerPos = Other.m_Pos;
				}
				if(Id == BotChar.HookedPlayer() || Other.HookedPlayer() == ClientId ||
					D <= 64.0f ||
					(Launch && distance(Other.m_Pos, ClosestPointOnSegment(Origin, End, Other.m_Pos)) <= 64.0f))
				{
					Avoid.Add(Other, Id);
				}
			}

			// 0ms client-tick No-Pullout Shield: if we have an enemy frozen & hooked on a 1-tile freeze, don't yank them onto dry tiles!
			if(Out.m_Hook && BotChar.m_HookState == HOOK_GRABBED && BotChar.HookedPlayer() >= 0 &&
				BotChar.HookedPlayer() < MAX_CLIENTS && (!HasPartner || BotChar.HookedPlayer() != GuardClientId))
			{
				const int HookedCid = BotChar.HookedPlayer();
				const CCharacterCore &HookedChar = GameClient()->m_aClients[HookedCid].m_Predicted;
				int EnFrzTicks = 0;
				bool EnInFrz = false;
				const bool EnFrozen = GetPlayerFreezeState(HookedCid, &EnFrzTicks, &EnInFrz) || HookedChar.m_FreezeStart > 0 || HookedChar.m_IsInFreeze;
				if(ArgonAvoidFreeze::ShouldReleaseHookOnFrozenEnemy(
					   Collision(), &GameClient()->m_Teams, vSw, BotChar, HookedChar, EnFrozen, Out.m_Direction, NoWeak))
				{
					Out.m_Hook = 0;
				}
			}

			// 0ms client-tick Anti-Unfreeze Guard: suppress stale bridge hammer presses that would free an already-frozen enemy onto dry ground
			const bool PressingFire = ((Out.m_Fire & 1) != 0) && ((PrevIn.m_Fire & 1) == 0);
			const bool UsingHammer = (Out.m_WantedWeapon == WEAPON_HAMMER + 1) ||
						 (Out.m_WantedWeapon == 0 && BotChar.m_ActiveWeapon == WEAPON_HAMMER);
			if(PressingFire && UsingHammer && ClosestEnemyId >= 0 && ClosestEnemyDist <= 64.0f)
			{
				const bool PartnerFrozenClose = HasPartner && distance(BotChar.m_Pos, PartnerChar.m_Pos) <= 72.0f &&
								(PartnerChar.m_FreezeStart > 0 || PartnerChar.m_IsInFreeze || IsFreezeAt(PartnerChar.m_Pos));
				if(!PartnerFrozenClose)
				{
					const CCharacterCore &TargetChar = GameClient()->m_aClients[ClosestEnemyId].m_Predicted;
					int EnFrzTicks = 0;
					bool EnInFrz = false;
					const bool EnFrozen = GetPlayerFreezeState(ClosestEnemyId, &EnFrzTicks, &EnInFrz) || TargetChar.m_FreezeStart > 0 || TargetChar.m_IsInFreeze;
					if(ArgonAvoidFreeze::ShouldSuppressUnfreezeHammer(
						   Collision(), &GameClient()->m_Teams, vSw, BotChar, TargetChar, EnFrozen, Out.m_TargetX, Out.m_TargetY, NoWeak))
					{
						Out.m_Fire = (PrevIn.m_Fire & ~1) & INPUT_STATE_MASK;
					}
				}
			}

			// 0ms client-tick Opportunistic Freeze Kill Hammer (fires before bridge lag if inescapable 15-tick freeze throw opens!)
			if((BIn.m_InFight || (HasNearbyEnemy && !m_aAiPlanner[Slot].IsInTransitZone(BotChar.m_Pos))) &&
				ClosestEnemyId >= 0 && ClosestEnemyDist <= 62.5f &&
				m_aAiHammerHelperCd[Slot] <= 0 && !m_aAiHammerHelperNeedRelease[Slot])
			{
				const CCharacterCore &TargetChar = GameClient()->m_aClients[ClosestEnemyId].m_Predicted;
				int EnFrzTicks = 0;
				bool EnInFrz = false;
				const bool EnFrozen = GetPlayerFreezeState(ClosestEnemyId, &EnFrzTicks, &EnInFrz) || TargetChar.m_FreezeStart > 0 || TargetChar.m_IsInFreeze;
				int KillTx = 0, KillTy = 0;
				if(ArgonAvoidFreeze::PlanInstantKillHammer(
					   Collision(), &GameClient()->m_Teams, vSw, BotChar, TargetChar, EnFrozen, NoWeak, &KillTx, &KillTy))
				{
					Out.m_WantedWeapon = WEAPON_HAMMER + 1;
					Out.m_TargetX = KillTx;
					Out.m_TargetY = KillTy;
					Out.m_Fire = (Out.m_Fire + ((Out.m_Fire & 1) ? 2 : 1)) & INPUT_STATE_MASK;
					m_aAiHammerHelperCd[Slot] = 10;
					m_aAiHammerHelperNeedRelease[Slot] = true;
				}
			}

			const bool ArmAirbag = BIn.m_InFight || HasEnemyPuller || (HasNearbyEnemy && !m_aAiPlanner[Slot].IsInTransitZone(BotChar.m_Pos));
			if(ArmAirbag)
			{
				if(PlayerHook || Launch || HasEnemyPuller)
					Avoid.Adjust(Out, 16, true, vSw);

				const int TriggerHorizon = HasEnemyPuller ? 14 : 11;
				const int Imminent = ArgonAvoidFreeze::SimulatePathEx(
					Collision(), &GameClient()->m_Teams, vSw, BotChar,
					Out.m_Direction, Out.m_Jump ? 1 : 0, 0, Out.m_Hook ? 1 : 0,
					Out.m_Direction, TriggerHorizon, TriggerHorizon, HasEnemyPuller, EnemyPullerPos, NoWeak);
				if(Imminent > 0 || HasEnemyPuller)
				{
					SAvoidFreezeConfig AfCfg;
					AfCfg.m_LookaheadTicks = TriggerHorizon;
					AfCfg.m_AllowJump = true;
					AfCfg.m_AllowHook = true;
					AfCfg.m_CheckStartIgnore = false;
					AfCfg.m_StartIgnore = false;
					AfCfg.m_InBlockCombat = true;
					AfCfg.m_StrictHorizon = true;
					AfCfg.m_AllowWallRescueInCombat = true;
					AfCfg.m_HasEnemyPuller = HasEnemyPuller;
					AfCfg.m_EnemyPullerPos = EnemyPullerPos;
					AfCfg.m_NoWeakHookAndBounce = NoWeak;
					AfCfg.m_PredTick = CurTick;
					AfCfg.m_LocalCid = ClientId;
					ArgonAvoidFreeze::ApplyAvoidFreeze(Collision(), &GameClient()->m_Teams, vSw, BotChar, &Out, AfCfg, false);
				}
			}
		}
		return CommitOut(Out);
	}
	m_aBridgeFireRevision[Conn] = 0;
	// Never interleave a second planner's hook or respawn with a DDNet-AI route.
	if(Started || m_AiNodeBridge.IsConnected() || !GameClient()->m_Snap.m_aCharacters[ClientId].m_Active)
	{
		CNetObj_PlayerInput Idle = PrevIn;
		Idle.m_Direction = Idle.m_Jump = Idle.m_Hook = 0;
		Idle.m_Fire = (Idle.m_Fire + (Idle.m_Fire & 1)) & INPUT_STATE_MASK;
		if(Idle.m_TargetX == 0 && Idle.m_TargetY == 0)
			Idle.m_TargetY = -1;
		return CommitOut(Idle);
	}

	// Helper: DDNet-AI Auto-Respawn + /kill KillFallback (exact killFallback.ts behavior for Main & Dummy)
	auto TriggerAiRespawn = [&](const char *pReason) {
		if(NowTime - m_aAiLastKillTime[Slot] < Freq * 5)
			return;
		m_aAiLastKillTime[Slot] = NowTime;
		m_aAiKillSentTime[Slot] = NowTime;
		m_aAiPendingSlashKill[Slot] = !IsDummy; // /kill chat fallback for main if server has Kill Protection
		m_aAiPlanner[Slot].ClearNavRespawn();
		m_aAiPlanner[Slot].Reset();
		m_aAiSentHistory[Slot].clear();
		for(int k = 0; k < MAX_CLIENTS; k++)
		{
			m_aAiLastSeenDist[Slot][k] = -1.0f;
			m_aAiFrozenSinceTick[Slot][k] = -1;
		}
		m_aWbLowerRole[Slot] = false;
		m_aWbWantSince[Slot] = -1;
		if(IsDummy)
			SendDummyKill();
		else
			GameClient()->SendKill();
		(void)pReason;
	};

	// Check pending /kill fallback (if protocol SendKill was blocked by server Kill Protection for >= 1s)
	if(!IsDummy && m_aAiPendingSlashKill[Slot] && (NowTime - m_aAiKillSentTime[Slot] >= Freq))
	{
		m_aAiPendingSlashKill[Slot] = false;
		if(g_Config.m_ClArgonAiAutoRespawn && (BotChar.m_FreezeStart > 0 || BotChar.m_IsInFreeze || BotChar.m_DeepFrozen || m_aAiPlanner[Slot].NeedsRespawnForNav()))
		{
			GameClient()->m_Chat.SendChatQueued("/kill");
		}
	}

	const int AiMode = std::clamp(g_Config.m_ClArgonAiMode, 0, 4); // 0=Bodyguard, 1=FullMap, 2=LeftWB, 3=RightWB, 4=AutoWB
	const bool IsWbMode = (AiMode >= 2 && AiMode <= 4);
	const bool IsFullMapMode = (AiMode == 1);
	const bool BodyguardOnly = (AiMode == 0) && IsDummy && g_Config.m_ClArgonBodyguard && !g_Config.m_ClArgonDummyBlocker && !m_DummyBlockKeyHeld;
	const float GuardDist = (float)std::clamp(g_Config.m_ClArgonBodyguardDistance, 50, 800);
	const int GuardMode = std::clamp(g_Config.m_ClArgonBodyguardMode, 0, 2);
	float EngagementRadius = IsFullMapMode ? 100000.0f : (float)g_Config.m_ClArgonDummyBlockerRadius;
	if(!IsFullMapMode && EngagementRadius < 200.0f)
		EngagementRadius = 800.0f;
	if(BodyguardOnly && GuardMode == 1)
		EngagementRadius = std::max(GuardDist + 220.0f, 320.0f);

	// Resolve WB side (-1 = Left WB, +1 = Right WB, 0 = none)
	int WbSide = 0;
	if(IsWbMode && m_aAiPlanner[Slot].HasWb())
	{
		if(AiMode == 2)
			WbSide = -1;
		else if(AiMode == 3)
			WbSide = 1;
		else
		{
			int LeftCount = 0, RightCount = 0;
			for(int i = 0; i < MAX_CLIENTS; ++i)
			{
				if(i == ClientId || !GameClient()->m_Snap.m_aCharacters[i].m_Active || GameClient()->m_aClients[i].m_Team == TEAM_SPECTATORS)
					continue;
				vec2 P = GameClient()->m_aClients[i].m_Predicted.m_Pos;
				if(m_aAiPlanner[Slot].IsInWbZone(-1, P))
					LeftCount++;
				if(m_aAiPlanner[Slot].IsInWbZone(1, P))
					RightCount++;
			}
			WbSide = m_aAiPlanner[Slot].PickAutoWbSide(LeftCount, RightCount, BotChar.m_Pos);
		}
	}

	// Fallback C++ planner while Node engine warms up: Reuse PrevIn already populated above

	// Check freeze state of the bot itself + DDNet-AI Auto-Respawn
	// IMPORTANT: If actively crossing Copy Love Box freeze tube / drop chute, freezing mid-air is EXPECTED (crossing.ts:466)!
	int SelfFreezeTicks = 0;
	bool SelfInFreeze = false;
	bool BotFrozen = GetPlayerFreezeState(ClientId, &SelfFreezeTicks, &SelfInFreeze) || BotChar.m_DeepFrozen;
	if(BotFrozen)
	{
		if(WbSide != 0 && m_aAiPlanner[Slot].IsCrossingActive() && !BotChar.m_DeepFrozen)
		{
			const SArgonWbSide &Side = m_aAiPlanner[Slot].GetWbSide(WbSide);
			vec2 SpotPos = !Side.m_vSpots.empty() ? vec2((float)Side.m_vSpots[0].x * 32.0f + 16.0f, (float)Side.m_vSpots[0].y * 32.0f + 16.0f) : BotChar.m_Pos;
			CNetObj_PlayerInput Nav = m_aAiPlanner[Slot].NavigateTo(Collision(), BotChar.m_Tuning, BotChar, SpotPos, PrevIn, CurTick, WbSide, true, SelfFreezeTicks);
			if(m_aAiPlanner[Slot].IsCrossingActive())
				return CommitOut(Nav);
		}

		if(m_aAiFrozenTicks[Slot] == 0 && !m_aAiPlanner[Slot].IsInTransitZone(BotChar.m_Pos))
			m_aAiPlanner[Slot].NoteSelfFrozen(BotChar.m_Pos, BotChar.m_Vel);
		m_aAiFrozenTicks[Slot]++;
		if(IsDummy)
			m_DummyFrozenTicks++;

		if(g_Config.m_ClArgonAiAutoRespawn)
		{
			const int RespawnTicks = std::clamp(g_Config.m_ClArgonAiRespawnSec, 1, 20) * 50;
			const bool DeepTooLong = BotChar.m_DeepFrozen && m_aAiFrozenTicks[Slot] >= 75;
			const bool PartnerRescuing = HasPartner && !PartnerChar.m_DeepFrozen &&
						     !(PartnerChar.m_FreezeStart > 0 || PartnerChar.m_IsInFreeze) &&
						     distance(BotChar.m_Pos, PartnerChar.m_Pos) < 120.0f;
			if(DeepTooLong || (!PartnerRescuing && m_aAiFrozenTicks[Slot] >= RespawnTicks))
			{
				TriggerAiRespawn("frozen");
				m_aAiFrozenTicks[Slot] = 0;
				if(IsDummy)
					m_DummyFrozenTicks = 0;
			}
		}
		else if(IsDummy && g_Config.m_ClArgonDummyAutoReset && m_DummyFrozenTicks >= 500)
		{
			SendDummyKill();
			m_DummyFrozenTicks = 0;
			m_DummyParkouring = true;
			m_DummyParkourIndex = 0;
			m_DummyParkourStuckTimer = 0;
		}
		if(IsDummy)
		{
			CNetObj_PlayerInput Neutral = PrevIn;
			if((Neutral.m_Fire & 1) != 0)
				Neutral.m_Fire = (PrevIn.m_Fire + 1) & ~1;
			Neutral.m_Direction = 0;
			Neutral.m_Jump = 0;
			Neutral.m_Hook = 0;
			return CommitOut(Neutral);
		}
		return false;
	}
	m_aAiFrozenTicks[Slot] = 0;
	if(IsDummy)
		m_DummyFrozenTicks = 0;

	// If navigator detected bot is trapped/unreachable from WB or stalled -> Auto-Respawn back to spawn!
	if(g_Config.m_ClArgonAiAutoRespawn && m_aAiPlanner[Slot].NeedsRespawnForNav())
	{
		TriggerAiRespawn("nav-stuck");
		return true;
	}

	// 1. High-priority Partner Rescue (if guarded player is frozen and reachable)
	int PartnerFreezeTicks = 0;
	bool PartnerInFreeze = false;
	const bool PartnerFrozen = HasPartner && (GetPlayerFreezeState(GuardClientId, &PartnerFreezeTicks, &PartnerInFreeze) || PartnerChar.m_DeepFrozen);
	if(HasPartner && PartnerFrozen && !PartnerChar.m_DeepFrozen && CollisionIsValid())
	{
		ArgonAvoidFreeze::SCoopAledPlan Plan;
		if(ArgonAvoidFreeze::PlanCoopAledRescue(
			   Collision(),
			   &GameClient()->m_Teams,
			   GameClient()->m_PredictedWorld.Switchers(),
			   BotChar,
			   PartnerChar,
			   PartnerFrozen,
			   false,
			   true,
			   0,
			   g_Config.m_SvNoWeakHook != 0,
			   &Plan))
		{
			CNetObj_PlayerInput Rescue = PrevIn;
			if(ApplyCoopAledPlan(Plan, &Rescue, nullptr, nullptr))
			{
				Rescue = m_aAiPlanner[Slot].Guard(Collision(), BotChar.m_Tuning, BotChar, Rescue, PrevIn);
				return CommitOut(Rescue);
			}
		}
	}

	const int LocalTeam = GameClient()->m_Teams.Team(ClientId);
	const bool BothBlocking = HasPartner && g_Config.m_ClArgonBlockTeamwork &&
				  (g_Config.m_ClArgonBlockBot || m_MainBlockKeyHeld) &&
				  (g_Config.m_ClArgonDummyBlocker || g_Config.m_ClArgonBodyguard || m_DummyBlockKeyHeld);

	// If in WB mode and bot is crossing OR not inside WB hall yet, finish crossing/navigation into WB hall!
	if(WbSide != 0 && (m_aAiPlanner[Slot].IsCrossingActive() || !m_aAiPlanner[Slot].IsInWbHall(WbSide, BotChar.m_Pos)))
	{
		const SArgonWbSide &Side = m_aAiPlanner[Slot].GetWbSide(WbSide);
		vec2 SpotPos = !Side.m_vSpots.empty() ? vec2((float)Side.m_vSpots[0].x * 32.0f + 16.0f, (float)Side.m_vSpots[0].y * 32.0f + 16.0f) : BotChar.m_Pos;
		CNetObj_PlayerInput Nav = m_aAiPlanner[Slot].NavigateTo(Collision(), BotChar.m_Tuning, BotChar, SpotPos, PrevIn, CurTick, WbSide, false, 0);
		m_BlockTargetCid[Slot] = -1;
		return CommitOut(Nav);
	}

	// Update 1-to-1 ddnet-ai atUs / atFriend / frozenSince / inputIdle memory (150t aggressor, 500t AFK)
	for(int i = 0; i < MAX_CLIENTS; ++i)
	{
		if(i == ClientId || !GameClient()->m_Snap.m_aCharacters[i].m_Active || GameClient()->m_aClients[i].m_Team == TEAM_SPECTATORS)
		{
			m_aAiAtUsTick[Slot][i] = 0;
			m_aAiAtFriendTick[Slot][i] = 0;
			m_aAiFrozenSinceTick[Slot][i] = -1;
			m_aAiLastSeenDist[Slot][i] = -1.0f;
			m_aAiLastInputSig[Slot][i].m_Valid = false;
			continue;
		}
		const CCharacterCore &TChar = GameClient()->m_aClients[i].m_Predicted;
		const bool TFrozen = GetPlayerFreezeState(i, nullptr, nullptr) || TChar.m_DeepFrozen;
		if(TFrozen)
		{
			if(m_aAiFrozenSinceTick[Slot][i] < 0 || CurTick < m_aAiFrozenSinceTick[Slot][i])
				m_aAiFrozenSinceTick[Slot][i] = CurTick;
		}
		else
		{
			m_aAiFrozenSinceTick[Slot][i] = -1;
		}

		const int TAttack = GameClient()->m_Snap.m_aCharacters[i].m_Cur.m_AttackTick;
		SAiInputSig &Sig = m_aAiLastInputSig[Slot][i];
		if(!Sig.m_Valid)
		{
			Sig = {true, TChar.m_Pos.x, TChar.m_Vel.x, TChar.m_Vel.y, TChar.m_HookState, TChar.m_Angle, TAttack};
			m_aAiInputFirstSeenTick[Slot][i] = CurTick;
			m_aAiInputChangedTick[Slot][i] = -1;
		}
		else
		{
			bool Changed = (std::fabs(TChar.m_Pos.x - Sig.m_PosX) > 0.25f) ||
				       (std::fabs(TChar.m_Vel.x - Sig.m_VelX) > 0.05f) ||
				       (std::fabs(TChar.m_Vel.y - Sig.m_VelY) > 0.05f) ||
				       (TChar.m_HookState != Sig.m_HookState) ||
				       (TChar.m_Angle != Sig.m_Angle) ||
				       (TAttack != Sig.m_AttackTick);
			if(Changed)
			{
				Sig = {true, TChar.m_Pos.x, TChar.m_Vel.x, TChar.m_Vel.y, TChar.m_HookState, TChar.m_Angle, TAttack};
				m_aAiInputChangedTick[Slot][i] = CurTick;
			}
		}

		float D = distance(BotChar.m_Pos, TChar.m_Pos);
		if(TChar.HookedPlayer() == ClientId || (D <= 240.0f && !TFrozen))
			m_aAiAtUsTick[Slot][i] = CurTick;
		if(HasPartner && (TChar.HookedPlayer() == GuardClientId || (distance(PartnerChar.m_Pos, TChar.m_Pos) <= 240.0f && !TFrozen)))
			m_aAiAtFriendTick[Slot][i] = CurTick;
	}

	auto IsInputIdle = [&](int i) -> bool {
		const SAiInputSig &Sig = m_aAiLastInputSig[Slot][i];
		if(!Sig.m_Valid)
			return false;
		int Changed = m_aAiInputChangedTick[Slot][i];
		if(Changed < 0)
			return (CurTick - m_aAiInputFirstSeenTick[Slot][i]) > 500;
		return (CurTick - Changed) > 500;
	};
	auto AwayInGame = [&](int i) -> bool {
		const bool ServerAfk = GameClient()->m_aClients[i].m_Afk || GameClient()->m_aClients[i].m_Paused || GameClient()->m_aClients[i].m_Spec;
		return ServerAfk || IsInputIdle(i);
	};
	(void)m_aAiPlanner[Slot].GetWbSide(1);

	// Exact ddnet-ai wbLowerRole & wbGuard state for Wayblock corridor / shelf intercept
	bool WbLowerRole = false;
	bool WbHasGuardAnchor = false;
	ivec2 WbGuardAnchor(0, 0);
	int WbCorridorTarget = -1;
	int WbRoute2Target = -1;
	if(WbSide != 0)
	{
		const SArgonWbSide &Side = m_aAiPlanner[Slot].GetWbSide(WbSide);
		const SArgonWbGuardGeom Geom = m_aAiPlanner[Slot].GetWbGuardGeom(WbSide);
		if(!Side.m_vSpots.empty())
		{
			const ivec2 FirstSpot = Side.m_vSpots[0];
			const int LoX = std::min(FirstSpot.x, Geom.m_Job.x) - 2;
			const int HiX = std::max(FirstSpot.x, Geom.m_Job.x) + 2;
			const int MyTx = (int)std::floor(BotChar.m_Pos.x / 32.0f);
			const int MyTy = (int)std::floor(BotChar.m_Pos.y / 32.0f);
			const bool OnFirst = (std::abs(MyTx - FirstSpot.x) <= 1 && std::abs(MyTy - FirstSpot.y) <= 1);
			const bool Below = m_aAiPlanner[Slot].IsInWbHall(WbSide, BotChar.m_Pos) && (MyTy - FirstSpot.y >= 4);
			bool Held = false;
			bool Race = false;
			for(int f = 0; f < MAX_CLIENTS; ++f)
			{
				if(f == ClientId || !GameClient()->m_Snap.m_aCharacters[f].m_Active || GameClient()->m_aClients[f].m_Team == TEAM_SPECTATORS)
					continue;
				bool IsFriendly = (HasPartner && f == GuardClientId) ||
						  IsTeamPlayer(f) ||
						  (LocalTeam > 0 && GameClient()->m_Teams.SameTeam(ClientId, f)) ||
						  (!IsWarPlayer(f) && GameClient()->m_aClients[f].m_Friend);
				if(!IsFriendly)
					continue;
				const CCharacterCore &FC = GameClient()->m_aClients[f].m_Predicted;
				if(!(HasPartner && f == GuardClientId) && GetPlayerFreezeState(f, nullptr, nullptr))
					continue;
				int Fx = (int)std::floor(FC.m_Pos.x / 32.0f);
				int Fy = (int)std::floor(FC.m_Pos.y / 32.0f);
				if(Fx >= LoX && Fx <= HiX && std::abs(Fy - FirstSpot.y) <= 1)
					Held = true;
				if(HasPartner && f == GuardClientId && OnFirst && std::abs(Fx - FirstSpot.x) <= 1 && std::abs(Fy - FirstSpot.y) <= 1 && ClientId > f)
					Race = true;
			}
			if(Held && !OnFirst)
				m_aWbLowerHeldTick[Slot] = CurTick;
			else if(OnFirst)
				m_aWbLowerHeldTick[Slot] = -10000;
			int SinceHeld = CurTick - m_aWbLowerHeldTick[Slot];
			bool WantLower = Race || Below || (!OnFirst && (Held || (SinceHeld >= 0 && SinceHeld < 25)));
			if(WantLower == m_aWbLowerRole[Slot])
			{
				m_aWbWantSince[Slot] = -1;
			}
			else
			{
				if(m_aWbWantSince[Slot] < 0 || CurTick < m_aWbWantSince[Slot])
					m_aWbWantSince[Slot] = CurTick;
				if(Race || CurTick - m_aWbWantSince[Slot] >= 10)
				{
					m_aWbLowerRole[Slot] = WantLower;
					m_aWbWantSince[Slot] = -1;
				}
			}
			WbLowerRole = m_aWbLowerRole[Slot];

			if(!WbLowerRole && (MyTy - Geom.m_Job.y) < 4)
			{
				bool Route1 = false;
				bool RopedWithNonCorridor = false;
				std::vector<int> vCorridor;
				int BestRoute2Frz = 1e9;
				for(int i = 0; i < MAX_CLIENTS; ++i)
				{
					if(i == ClientId || (HasPartner && i == GuardClientId))
						continue;
					if(!GameClient()->m_Snap.m_aCharacters[i].m_Active || GameClient()->m_aClients[i].m_Team == TEAM_SPECTATORS)
						continue;
					if(LocalTeam > 0 && GameClient()->m_Teams.SameTeam(ClientId, i))
						continue;
					if(IsTeamPlayer(i) || (!IsWarPlayer(i) && GameClient()->m_aClients[i].m_Friend))
						continue;
					const CCharacterCore &TC = GameClient()->m_aClients[i].m_Predicted;
					if(TC.m_Solo || TC.m_DeepFrozen)
						continue;
					int Tx = (int)std::floor(TC.m_Pos.x / 32.0f);
					int Ty = (int)std::floor(TC.m_Pos.y / 32.0f);
					int TFrz = 0;
					bool TInFrz = false;
					bool TFrozen = GetPlayerFreezeState(i, &TFrz, &TInFrz);
					if(TFrozen)
					{
						bool OnLowerTarget = Geom.m_Shelf.Contains(Tx, Ty) || (Geom.m_Column.Contains(Tx, Ty) && TC.m_Vel.y > 2.0f);
						if(OnLowerTarget && !m_aAiPlanner[Slot].IsSealedFreeze(Collision(), TC.m_Pos, TC.m_Vel))
						{
							if(BotChar.HookedPlayer() == i || TFrz < BestRoute2Frz)
							{
								BestRoute2Frz = (BotChar.HookedPlayer() == i) ? -1 : TFrz;
								WbRoute2Target = i;
							}
						}
						else if(Geom.m_Landing.Contains(Tx, Ty) || (Geom.m_Foot.Contains(Tx, Ty) && TC.m_Vel.y > 2.0f))
						{
							Route1 = true;
						}
					}
					else if(Geom.m_Corridor.Contains(Tx, Ty))
					{
						vCorridor.push_back(i);
					}
					else if((Geom.m_Foot.Contains(Tx, Ty) || Geom.m_Passage.Contains(Tx, Ty)) && TC.m_Vel.y > 0.0f)
					{
						Route1 = true;
					}
					if(!Geom.m_Corridor.Contains(Tx, Ty) && (TC.HookedPlayer() == ClientId || BotChar.HookedPlayer() == i))
						RopedWithNonCorridor = true;
				}
				if(Route1 && BotChar.HookedPlayer() != WbRoute2Target)
					WbRoute2Target = -1;

				vec2 HomePos((float)FirstSpot.x * 32.0f + 16.0f, (float)FirstSpot.y * 32.0f + 16.0f);
				bool StepOffNeeded = false;
				if(!RopedWithNonCorridor && !vCorridor.empty())
				{
					float BestCorDist = 373.0f;
					bool HomeRope = false;
					bool HomeNear = false;
					for(int Cid : vCorridor)
					{
						vec2 Tp = GameClient()->m_aClients[Cid].m_Predicted.m_Pos;
						float D = distance(BotChar.m_Pos, Tp);
						if(D <= 372.0f && Collision()->IntersectLineTeleHook(BotChar.m_Pos, Tp, nullptr, nullptr) == 0 && D < BestCorDist)
						{
							BestCorDist = D;
							WbCorridorTarget = Cid;
						}
						float Dh = distance(HomePos, Tp);
						if(Dh <= 372.0f && Collision()->IntersectLineTeleHook(HomePos, Tp, nullptr, nullptr) == 0)
							HomeRope = true;
						else if(Dh <= 412.0f)
							HomeNear = true;
					}
					StepOffNeeded = (HomeNear && !HomeRope);
				}
				if(WbRoute2Target >= 0)
				{
					WbHasGuardAnchor = true;
					WbGuardAnchor = Geom.m_Job;
				}
				else if(StepOffNeeded)
				{
					WbHasGuardAnchor = true;
					WbGuardAnchor = Geom.m_StepOff;
				}
			}
		}
	}

	// 2. Exact 1-to-1 ddnet-ai pickTarget() (bot.ts:8602-8773)
	const int PrevTargetCid = m_BlockTargetCid[Slot];
	int BestCid = -1;
	float BestScore = -1e9f;
	bool KeepSettled = false;

	const bool MeInWbHall = (WbSide != 0) && m_aAiPlanner[Slot].IsInWbHall(WbSide, BotChar.m_Pos);
	bool RopeOnUs = false;
	bool Hunted = false;
	for(int k = 0; k < MAX_CLIENTS; ++k)
	{
		if(k == ClientId || !GameClient()->m_Snap.m_aCharacters[k].m_Active || GameClient()->m_aClients[k].m_Team == TEAM_SPECTATORS)
			continue;
		bool IsFriendly = (HasPartner && k == GuardClientId) || IsTeamPlayer(k) ||
				  (LocalTeam > 0 && GameClient()->m_Teams.SameTeam(ClientId, k)) ||
				  (!IsWarPlayer(k) && GameClient()->m_aClients[k].m_Friend);
		if(IsFriendly)
			continue;
		const CCharacterCore &KC = GameClient()->m_aClients[k].m_Predicted;
		if(KC.HookedPlayer() == ClientId)
		{
			RopeOnUs = true;
			if(!GetPlayerFreezeState(k, nullptr, nullptr))
				Hunted = true;
		}
		else if(!GetPlayerFreezeState(k, nullptr, nullptr) && m_aAiAtUsTick[Slot][k] > 0 && CurTick >= m_aAiAtUsTick[Slot][k] && (CurTick - m_aAiAtUsTick[Slot][k]) < 150)
		{
			Hunted = true;
		}
	}

	for(int i = 0; i < MAX_CLIENTS; ++i)
	{
		if(i == ClientId || (HasPartner && i == GuardClientId))
			continue;
		if(!GameClient()->m_Snap.m_aCharacters[i].m_Active)
			continue;
		if(GameClient()->m_aClients[i].m_Team == TEAM_SPECTATORS)
			continue;
		if(LocalTeam > 0 && GameClient()->m_Teams.SameTeam(ClientId, i))
			continue;
		if(IsTeamPlayer(i))
			continue;

		const bool IsWar = IsWarPlayer(i);
		if(!IsWar && GameClient()->m_aClients[i].m_Friend)
			continue;

		const CCharacterCore &TChar = GameClient()->m_aClients[i].m_Predicted;
		if(TChar.m_Solo || TChar.m_DeepFrozen)
			continue;
		if(!IsWar && AwayInGame(i))
			continue;

		const float DistToBot = distance(BotChar.m_Pos, TChar.m_Pos);
		const float DistToGuard = HasPartner ? distance(PartnerChar.m_Pos, TChar.m_Pos) : DistToBot;
		const bool ThreateningGuard = HasPartner && (TChar.HookedPlayer() == GuardClientId || DistToGuard < 160.0f);
		const bool AtUsMemory = (m_aAiAtUsTick[Slot][i] > 0) && (CurTick >= m_aAiAtUsTick[Slot][i]) && ((CurTick - m_aAiAtUsTick[Slot][i]) < 150);
		const bool AtFriendMemory = (m_aAiAtFriendTick[Slot][i] > 0) && (CurTick >= m_aAiAtFriendTick[Slot][i]) && ((CurTick - m_aAiAtFriendTick[Slot][i]) < 150);

		if(DistToBot > 1600.0f) // TARGET_MAX_PX = 1600
			continue;

		if(BodyguardOnly && GuardMode == 0 && !ThreateningGuard && TChar.HookedPlayer() != ClientId)
			continue;
		if(BodyguardOnly && GuardMode == 1 && DistToGuard > EngagementRadius && DistToBot > EngagementRadius && !ThreateningGuard)
			continue;

		bool InWb = false;
		bool Counter = false;
		bool LeashKept = false;
		if(WbSide != 0)
		{
			if(m_aAiPlanner[Slot].IsInAvoidBox(TChar.m_Pos))
				continue;
			bool InLeash = m_aAiPlanner[Slot].IsInWbLeash(WbSide, TChar.m_Pos);
			if(!MeInWbHall)
			{
				if(!IsWar)
					continue;
			}
			else
			{
				bool RopedWith = (TChar.HookedPlayer() == ClientId || BotChar.HookedPlayer() == i);
				if(AtUsMemory && DistToBot <= 380.0f + 180.0f && !InLeash)
					Counter = true;
				if(!RopedWith && !IsWar && !Counter && i != WbCorridorTarget && !InLeash)
					continue;
			}
			InWb = m_aAiPlanner[Slot].IsInWbZone(WbSide, TChar.m_Pos);
		}
		else if(IsFullMapMode && m_aAiPlanner[Slot].IsInAvoidBox(TChar.m_Pos))
		{
			continue;
		}

		// Exact ddnet-ai settled/sealed/finishing target check (bot.ts:8700-8728)
		int EnFrzTicks = 0;
		bool EnInFrz = false;
		const bool EnFrozen = GetPlayerFreezeState(i, &EnFrzTicks, &EnInFrz);
		const int FrozenFor = (EnFrozen && m_aAiFrozenSinceTick[Slot][i] >= 0 && CurTick >= m_aAiFrozenSinceTick[Slot][i]) ? (CurTick - m_aAiFrozenSinceTick[Slot][i]) : 0;
		const bool RopedTarget = (TChar.HookedPlayer() == ClientId || BotChar.HookedPlayer() == i);
		const bool Sealed = !RopedTarget && (i != WbCorridorTarget) && EnFrozen && m_aAiPlanner[Slot].IsSealedFreeze(Collision(), TChar.m_Pos, TChar.m_Vel);
		const bool Finishing = EnFrozen && !Sealed && (i == PrevTargetCid) && FrozenFor <= 150 && m_aAiPlanner[Slot].IsNearFreeze(Collision(), TChar.m_Pos);
		const bool Settled = EnFrozen && (Sealed || (!Finishing && FrozenFor > 30 && !RopedTarget));
		if(Settled)
		{
			if(i == PrevTargetCid && !LeashKept)
				KeepSettled = true;
			continue;
		}

		const bool OutOfReach = (DistToBot >= 420.0f) && !IsWar && !RopedTarget && (i != WbCorridorTarget) &&
					(Collision()->IntersectLine(BotChar.m_Pos, TChar.m_Pos, nullptr, nullptr) != 0);

		float Score = 0.0f;
		if(IsWar)
			Score += 900.0f;
		if(TChar.HookedPlayer() == ClientId)
			Score += 1000.0f;
		if(BotChar.HookedPlayer() == i)
			Score += 800.0f;
		if(Finishing && DistToBot < 320.0f && !Hunted)
			Score += 600.0f; // FINISH_BLOCK_SCORE

		const int EnAttackTick = GameClient()->m_Snap.m_aCharacters[i].m_Cur.m_AttackTick;
		if(EnAttackTick > 0 && GameTickNow >= EnAttackTick && (GameTickNow - EnAttackTick) < 150 && DistToBot < 500.0f)
			Score += 500.0f; // AGGRESSOR_MEMORY_TICKS
		if(AtFriendMemory)
			Score += 450.0f; // AT_FRIEND_SCORE
		if(!RopeOnUs && HasPartner && TChar.HookedPlayer() == GuardClientId)
			Score += 700.0f; // PARTNER_ROPED_SCORE

		const float PrevDist = m_aAiLastSeenDist[Slot][i];
		if(PrevDist >= 0.0f && DistToBot < PrevDist - 1.0f)
			Score += 200.0f;
		m_aAiLastSeenDist[Slot][i] = DistToBot;

		if(i == PrevTargetCid)
		{
			const float Hold = 400.0f; // TARGET_HOLD_SCORE
			Score += (DistToBot <= 420.0f) ? Hold : Hold * std::max(0.0f, 1.0f - (DistToBot - 420.0f) / 400.0f);
		}
		Score -= DistToBot * 0.25f; // TARGET_DIST_WEIGHT
		if(OutOfReach)
			Score -= 700.0f; // OUT_OF_REACH_SCORE
		if(InWb)
			Score += 300.0f; // WB_ZONE_SCORE
		if(WbSide != 0 && (i == WbCorridorTarget || i == WbRoute2Target))
			Score += 5000.0f; // WB_CORRIDOR_SCORE

		if(Score > BestScore)
		{
			BestScore = Score;
			BestCid = i;
		}
	}
	if(BestCid < 0 && KeepSettled)
		BestCid = PrevTargetCid;

	// 3. No enemy in range -> WB Guard Spot Wander(still) / FullMap gameSpot roam + Wander / Bodyguard follow
	if(BestCid < 0)
	{
		m_BlockTargetCid[Slot] = -1;
		m_BlockAggroTimer[Slot] = 0;
		m_vBlockPath[Slot].clear();

		// WB Watch Idle: use wbGuard anchor or lower-role spot, walk if >40px away, else ddnet-ai wander(still) + Guard()!
		if(WbSide != 0)
		{
			const SArgonWbSide &Side = m_aAiPlanner[Slot].GetWbSide(WbSide);
			vec2 SpotPos = BotChar.m_Pos;
			if(WbHasGuardAnchor)
			{
				SpotPos = vec2((float)WbGuardAnchor.x * 32.0f + 16.0f, (float)WbGuardAnchor.y * 32.0f + 16.0f);
			}
			else if(!Side.m_vSpots.empty())
			{
				size_t StartIdx = (WbLowerRole && Side.m_vSpots.size() > 1) ? 1 : 0;
				ivec2 PickSpot = Side.m_vSpots[StartIdx];
				for(size_t si = StartIdx; si < Side.m_vSpots.size(); si++)
				{
					const ivec2 &Sp = Side.m_vSpots[si];
					bool Taken = false;
					for(int f = 0; f < MAX_CLIENTS; ++f)
					{
						if(f == ClientId || !GameClient()->m_Snap.m_aCharacters[f].m_Active || GameClient()->m_aClients[f].m_Team == TEAM_SPECTATORS)
							continue;
						const CCharacterCore &FC = GameClient()->m_aClients[f].m_Predicted;
						if(std::abs((int)std::floor(FC.m_Pos.x / 32.0f) - Sp.x) <= 1 && std::abs((int)std::floor(FC.m_Pos.y / 32.0f) - Sp.y) <= 1)
						{
							Taken = true;
							break;
						}
					}
					if(!Taken)
					{
						PickSpot = Sp;
						break;
					}
				}
				SpotPos = vec2((float)PickSpot.x * 32.0f + 16.0f, (float)PickSpot.y * 32.0f + 16.0f);
			}
			vec2 WatchPos((float)Side.m_Watch.x * 32.0f + 16.0f, (float)Side.m_Watch.y * 32.0f + 16.0f);

			if(distance(BotChar.m_Pos, SpotPos) > 40.0f)
			{
				CNetObj_PlayerInput Nav = m_aAiPlanner[Slot].NavigateTo(Collision(), BotChar.m_Tuning, BotChar, SpotPos, PrevIn, CurTick, WbSide);
				return CommitOut(Nav);
			}
			CNetObj_PlayerInput Hold = m_aAiPlanner[Slot].WanderStep(Collision(), BotChar.m_Tuning, BotChar, PrevIn, CurTick, true, SpotPos.x, true, WatchPos, !WbLowerRole);
			return CommitOut(Hold);
		}

		// FullMap autonomous mode: navigate toward busiest fight cluster (gameSpot) or wander safely with Guard()!
		if(IsFullMapMode)
		{
			vec2 BestClusterPos(0.0f, 0.0f);
			int BestClusterWeight = 0;
			for(int i = 0; i < MAX_CLIENTS; ++i)
			{
				if(i == ClientId || !GameClient()->m_Snap.m_aCharacters[i].m_Active || GameClient()->m_aClients[i].m_Team == TEAM_SPECTATORS)
					continue;
				vec2 Pi = GameClient()->m_aClients[i].m_Predicted.m_Pos;
				if(m_aAiPlanner[Slot].IsInAvoidBox(Pi))
					continue;
				int W = 0;
				for(int j = 0; j < MAX_CLIENTS; ++j)
				{
					if(j == ClientId || !GameClient()->m_Snap.m_aCharacters[j].m_Active || GameClient()->m_aClients[j].m_Team == TEAM_SPECTATORS)
						continue;
					if(distance(Pi, GameClient()->m_aClients[j].m_Predicted.m_Pos) <= 420.0f)
						W += GetPlayerFreezeState(j, nullptr, nullptr) ? 1 : 2;
				}
				if(W > BestClusterWeight)
				{
					BestClusterWeight = W;
					BestClusterPos = Pi;
				}
			}
			if(BestClusterWeight > 0 && distance(BotChar.m_Pos, BestClusterPos) > 360.0f)
			{
				CNetObj_PlayerInput Nav = m_aAiPlanner[Slot].NavigateTo(Collision(), BotChar.m_Tuning, BotChar, BestClusterPos, PrevIn, CurTick, 0);
				return CommitOut(Nav);
			}
			CNetObj_PlayerInput Roam = m_aAiPlanner[Slot].WanderStep(Collision(), BotChar.m_Tuning, BotChar, PrevIn, CurTick, false, 0.0f, false, vec2(0.0f, 0.0f), false);
			return CommitOut(Roam);
		}

		if(IsDummy && HasPartner)
		{
			const float TargetDist = g_Config.m_ClArgonBodyguard ? GuardDist : 110.0f;
			const float MinDist = std::max(55.0f, TargetDist * 0.55f);
			const float DistToGuard = distance(BotChar.m_Pos, PartnerChar.m_Pos);

			if(DistToGuard > TargetDist + 80.0f)
			{
				CNetObj_PlayerInput Nav = m_aAiPlanner[Slot].NavigateTo(Collision(), BotChar.m_Tuning, BotChar, PartnerChar.m_Pos, PrevIn, CurTick, 0);
				return CommitOut(Nav);
			}

			CNetObj_PlayerInput Follow = PrevIn;
			if((Follow.m_Fire & 1) != 0)
				Follow.m_Fire = (Follow.m_Fire + 1) & ~1;
			Follow.m_Hook = 0;
			Follow.m_Jump = 0;
			Follow.m_Direction = 0;

			vec2 Diff = PartnerChar.m_Pos - BotChar.m_Pos;
			if(DistToGuard < MinDist)
			{
				Follow.m_Direction = (BotChar.m_Pos.x < PartnerChar.m_Pos.x) ? -1 : 1;
			}
			else if(DistToGuard > TargetDist)
			{
				Follow.m_Direction = (Diff.x >= 0.0f) ? 1 : -1;
				if(Collision()->CheckPoint(BotChar.m_Pos + vec2(Follow.m_Direction * 20.0f, 0.0f)) || Diff.y < -48.0f)
					Follow.m_Jump = 1;
			}
			if(length(Diff) > 4.0f)
			{
				vec2 Look = normalize(Diff) * 250.0f;
				Follow.m_TargetX = round_to_int(Look.x);
				Follow.m_TargetY = round_to_int(Look.y);
			}

			Follow = m_aAiPlanner[Slot].Guard(Collision(), BotChar.m_Tuning, BotChar, Follow, PrevIn);
			return CommitOut(Follow);
		}
		return false;
	}

	// 4. Active enemy -> If far away in Full-Map / WB mode, BFS Navigate directly to them first!
	m_BlockTargetCid[Slot] = BestCid;
	m_BlockCelebrating[Slot] = false;

	const CCharacterCore &EnemyChar = GameClient()->m_aClients[BestCid].m_Predicted;
	const float DistToEnemy = distance(BotChar.m_Pos, EnemyChar.m_Pos);
	if(IsFullMapMode && DistToEnemy > 650.0f)
	{
		CNetObj_PlayerInput Nav = m_aAiPlanner[Slot].NavigateTo(Collision(), BotChar.m_Tuning, BotChar, EnemyChar.m_Pos, PrevIn, CurTick, 0);
		return CommitOut(Nav);
	}

	// 5. Close/Medium Combat -> Full 1-to-1 ddnet-ai Strong CEM + ThrowLines + WallSwing + PolishRope + opponent.json MLP
	int EnemyFreezeTicks = 0;
	bool EnemyInFreeze = false;
	GetPlayerFreezeState(BestCid, &EnemyFreezeTicks, &EnemyInFreeze);

	int SelfReloadTicks = 0;
	int LastAttackTick = GameClient()->m_Snap.m_aCharacters[ClientId].m_Cur.m_AttackTick;
	if(LastAttackTick > 0 && GameTickNow >= LastAttackTick)
	{
		int Elapsed = GameTickNow - LastAttackTick;
		if(Elapsed < 6)
			SelfReloadTicks = 6 - Elapsed;
	}

	CNetObj_PlayerInput EnemyInput = {};
	EnemyInput.m_Direction = (EnemyChar.m_Vel.x > 0.5f) ? 1 : ((EnemyChar.m_Vel.x < -0.5f) ? -1 : 0);
	EnemyInput.m_Hook = (EnemyChar.m_HookState == HOOK_FLYING || EnemyChar.m_HookState == HOOK_GRABBED) ? 1 : 0;
	EnemyInput.m_Jump = (EnemyChar.m_Vel.y < -4.0f) ? 1 : 0;
	const int EnemyAttackTick = GameClient()->m_Snap.m_aCharacters[BestCid].m_Cur.m_AttackTick;
	if(EnemyAttackTick > 0 && GameTickNow >= EnemyAttackTick && (GameTickNow - EnemyAttackTick) <= 1)
		EnemyInput.m_Fire = 1;
	float EnemyAng = (float)EnemyChar.m_Angle / 256.0f;
	EnemyInput.m_TargetX = round_to_int(std::cos(EnemyAng) * 300.0f);
	EnemyInput.m_TargetY = round_to_int(std::sin(EnemyAng) * 300.0f);
	EnemyInput.m_WantedWeapon = EnemyChar.m_ActiveWeapon + 1;

	std::vector<SArgonAiProjectile> vProjectiles;
	const int NumItems = Client()->SnapNumItems(IClient::SNAP_CURRENT);
	for(int idx = 0; idx < NumItems && vProjectiles.size() < 32; ++idx)
	{
		IClient::CSnapItem Item = Client()->SnapGetItem(IClient::SNAP_CURRENT, idx);
		if(Item.m_Type == NETOBJTYPE_PROJECTILE && Item.m_pData && Item.m_DataSize >= (int)sizeof(CNetObj_Projectile))
		{
			const auto *pProj = static_cast<const CNetObj_Projectile *>(Item.m_pData);
			float Dt = (float)std::max(0, CurTick - pProj->m_StartTick) / (float)Client()->GameTickSpeed();
			vec2 Vel((float)pProj->m_VelX / 100.0f, (float)pProj->m_VelY / 100.0f);
			vec2 Pos((float)pProj->m_X + Vel.x * Dt * 50.0f, (float)pProj->m_Y + Vel.y * Dt * 50.0f);
			vProjectiles.push_back({Pos, Vel});
		}
	}

	SArgonAiConfig AiCfg;
	AiCfg.m_Strong = (g_Config.m_ClArgonAiStrong != 0);
	AiCfg.m_AllowHammer = (g_Config.m_ClArgonBlockAutoHammer != 0) && !BotChar.m_HammerHitDisabled;
	AiCfg.m_NoHammerUnfreeze = (g_Config.m_ClArgonBlockNoHammerUnfreeze != 0);
	AiCfg.m_NoThawRope = true;
	AiCfg.m_SpinHammer = (g_Config.m_ClArgonBlockSpinHammer != 0);
	AiCfg.m_FastHammer = (g_Config.m_ClArgonBlockFastHammer != 0);
	AiCfg.m_UseGuardShield = true;
	AiCfg.m_WallDir = WbSide; // -1 = Left WB, +1 = Right WB, 0 = open map
	AiCfg.m_StandoffPx = (BodyguardOnly && GuardMode <= 1) ? std::min(GuardDist, 250.0f) : 250.0f;

	// Populate ddnet-ai spares list + up to 2 nearby third tees (planOthers = 2) for multi-tee physics simulation!
	struct SThirdCand
	{
		int m_Cid;
		float m_Dist;
	};
	std::vector<SThirdCand> vThirdCands;
	for(int i = 0; i < MAX_CLIENTS; ++i)
	{
		if(i == ClientId || i == BestCid || (HasPartner && i == GuardClientId) || !GameClient()->m_Snap.m_aCharacters[i].m_Active)
			continue;
		if(GameClient()->m_aClients[i].m_Team == TEAM_SPECTATORS)
			continue;
		const CCharacterCore &FChar = GameClient()->m_aClients[i].m_Predicted;
		float D = distance(BotChar.m_Pos, FChar.m_Pos);
		bool IsFriendly = IsTeamPlayer(i) ||
				  (LocalTeam > 0 && GameClient()->m_Teams.SameTeam(ClientId, i)) ||
				  (!IsWarPlayer(i) && GameClient()->m_aClients[i].m_Friend);
		if(IsFriendly && D <= 440.0f)
			AiCfg.m_vSpares.push_back({FChar.m_Pos, FChar.m_Vel});
		if(D <= 520.0f && !FChar.m_Solo && !FChar.m_DeepFrozen)
			vThirdCands.push_back({i, D});
	}
	if(HasPartner && distance(BotChar.m_Pos, PartnerChar.m_Pos) <= 440.0f)
		AiCfg.m_vSpares.push_back({PartnerChar.m_Pos, PartnerChar.m_Vel});

	std::sort(vThirdCands.begin(), vThirdCands.end(), [](const SThirdCand &A, const SThirdCand &B) { return A.m_Dist < B.m_Dist; });
	for(size_t ti = 0; ti < vThirdCands.size() && ti < 2; ti++)
	{
		int Tid = vThirdCands[ti].m_Cid;
		const CCharacterCore &TChar = GameClient()->m_aClients[Tid].m_Predicted;
		int TFrz = 0;
		bool TInFrz = false;
		GetPlayerFreezeState(Tid, &TFrz, &TInFrz);
		CNetObj_PlayerInput TIn = {};
		TIn.m_Direction = (TChar.m_Vel.x > 0.5f) ? 1 : ((TChar.m_Vel.x < -0.5f) ? -1 : 0);
		TIn.m_Hook = (TChar.m_HookState == HOOK_FLYING || TChar.m_HookState == HOOK_GRABBED) ? 1 : 0;
		TIn.m_Jump = (TChar.m_Vel.y < -4.0f) ? 1 : 0;
		float TAng = (float)TChar.m_Angle / 256.0f;
		TIn.m_TargetX = round_to_int(std::cos(TAng) * 300.0f);
		TIn.m_TargetY = round_to_int(std::sin(TAng) * 300.0f);
		AiCfg.m_vThirdTees.push_back({TChar, TFrz, TIn});
	}

	// Unpredicted slot (e.g. Dummy while Main plays): compensate RTT lag using buffered in-flight sent inputs
	const bool IsSlotPredicted = !IsDummy && GameClient()->Predict();
	if(!IsSlotPredicted && !m_aAiSentHistory[Slot].empty())
	{
		int LagTicks = std::clamp(Client()->PredGameTick(g_Config.m_ClDummy) - Client()->GameTick(g_Config.m_ClDummy), 0, 4);
		int N = std::min(LagTicks, (int)m_aAiSentHistory[Slot].size());
		for(int li = (int)m_aAiSentHistory[Slot].size() - N; li < (int)m_aAiSentHistory[Slot].size(); li++)
			AiCfg.m_vSelfInFlight.push_back(m_aAiSentHistory[Slot][li]);
	}

	if(DistToEnemy > 240.0f)
	{
		AiCfg.m_HasGoal = true;
		AiCfg.m_Goal = m_aAiPlanner[Slot].ComputeTravelWaypoint(Collision(), BotChar.m_Pos, EnemyChar.m_Pos, WbSide != 0, WbSide);
		AiCfg.m_TravelWeight = 0.35f;
	}
	else if(AiMode == 0 && IsDummy && HasPartner && (BodyguardOnly || g_Config.m_ClArgonBodyguard))
	{
		if(distance(BotChar.m_Pos, PartnerChar.m_Pos) > GuardDist + 140.0f)
		{
			AiCfg.m_HasGoal = true;
			AiCfg.m_Goal = PartnerChar.m_Pos;
			AiCfg.m_TravelWeight = 0.45f;
		}
	}

	CNetObj_PlayerInput Out = m_aAiPlanner[Slot].Decide(
		Collision(),
		BotChar.m_Tuning,
		BotChar,
		SelfFreezeTicks,
		SelfReloadTicks,
		EnemyChar,
		true,
		EnemyFreezeTicks,
		EnemyInput,
		HasPartner ? &PartnerChar : nullptr,
		PartnerFrozen,
		vProjectiles,
		PrevIn,
		CurTick,
		BestCid,
		AiCfg);

	return CommitOut(Out);
}

bool CArgon::HandleDummyBlocker(CNetObj_PlayerInput *pDummyInput, int DummyIndex)
{
	if(!g_Config.m_ClArgonDummyBlocker && !g_Config.m_ClArgonBodyguard && !m_DummyBlockKeyHeld)
	{
		m_aAiClientId[1] = -1;
		return false;
	}

	int DummyCid = GameClient()->m_aLocalIds[DummyIndex];
	int MainCid = GameClient()->m_aLocalIds[!DummyIndex];
	return ExecuteBlockerBot(pDummyInput, DummyCid, MainCid, true);
}

bool CArgon::HandleMainBlocker(CNetObj_PlayerInput *pInput, int DummyIndex)
{
	if(!g_Config.m_ClArgonBlockBot && !m_MainBlockKeyHeld)
	{
		m_aAiClientId[0] = -1;
		return false;
	}

	int MainCid = GameClient()->m_aLocalIds[DummyIndex];
	int PartnerCid = Client()->DummyConnected() ? GameClient()->m_aLocalIds[!DummyIndex] : MainCid;
	return ExecuteBlockerBot(pInput, MainCid, PartnerCid, false);
}

void CArgon::HandleBlockAssist(CNetObj_PlayerInput *pInput, int DummyIndex)
{
	const bool AnyEnabled = g_Config.m_ClArgonBlockKillHammer ||
				g_Config.m_ClArgonBlockAutoThrow ||
				g_Config.m_ClArgonBlockAntiHook ||
				g_Config.m_ClArgonBlockEdgeGuard ||
				g_Config.m_ClArgonBlockNoAccidentalUnfreeze ||
				g_Config.m_ClArgonBlockFreezeShield ||
				g_Config.m_ClArgonBlockAirDodge ||
				g_Config.m_ClArgonBlockWallSave ||
				g_Config.m_ClArgonBlockHammerDodge ||
				g_Config.m_ClArgonBlockTubeCross ||
				g_Config.m_ClArgonBlockAssistVisuals;

	if(!AnyEnabled || Client()->State() != IClient::STATE_ONLINE || !CollisionIsValid() ||
		g_Config.m_ClArgonBlockBot || m_MainBlockKeyHeld)
	{
		m_AssistHasLethal = false;
		m_AssistGuaranteed = false;
		m_vAssistArc.clear();
		m_AssistDangerCid = -1;
		m_aBlockAssistCache[DummyIndex] = SBlockAssistTickCache{};
		m_aAutoThrowHoldRelease[DummyIndex] = false;
		if(m_aBlockAssistNeedRelease[DummyIndex])
		{
			pInput->m_Fire = (pInput->m_Fire + 1) & ~1;
			m_aBlockAssistNeedRelease[DummyIndex] = false;
		}
		return;
	}

	const int CurTick = Client()->GameTick(DummyIndex);
	SBlockAssistTickCache &Cache = m_aBlockAssistCache[DummyIndex];

	auto ApplyCache = [&]() {
		if(Cache.m_SetDir)
			pInput->m_Direction = Cache.m_Dir;
		if(Cache.m_SetJump)
			pInput->m_Jump = Cache.m_Jump;
		if(Cache.m_SetHook)
			pInput->m_Hook = Cache.m_Hook;
		if(Cache.m_SetAim)
		{
			pInput->m_TargetX = Cache.m_TargetX;
			pInput->m_TargetY = Cache.m_TargetY;
		}
		if(Cache.m_SetWeapon)
			pInput->m_WantedWeapon = Cache.m_WantedWeapon;
		if(Cache.m_CancelFire && (pInput->m_Fire & 1) != 0)
			pInput->m_Fire = (pInput->m_Fire - 1) & INPUT_STATE_MASK;
	};

	// CRITICAL 50Hz TICK LOCK: SnapInput runs at 200-500 FPS!
	// Never re-run physics simulations or re-increment m_Fire on sub-tick render frames!
	if(CurTick == Cache.m_Tick)
	{
		ApplyCache();
		return;
	}

	Cache = SBlockAssistTickCache{};
	Cache.m_Tick = CurTick;

	// 0. Cleanly release auto-triggered hammer & restore previous weapon (once per 50Hz tick)
	if(m_aBlockAssistNeedRelease[DummyIndex])
	{
		pInput->m_Fire = (pInput->m_Fire + 1) & ~1;
		m_aBlockAssistNeedRelease[DummyIndex] = false;
	}
	if(m_aBlockAssistCooldown[DummyIndex] > 0)
		m_aBlockAssistCooldown[DummyIndex]--;
	if(m_aBlockAssistRestoreTimer[DummyIndex] > 0)
	{
		m_aBlockAssistRestoreTimer[DummyIndex]--;
		if(m_aBlockAssistRestoreTimer[DummyIndex] == 0 && m_aBlockAssistRestoreWeapon[DummyIndex] >= 0)
		{
			Cache.m_SetWeapon = true;
			Cache.m_WantedWeapon = m_aBlockAssistRestoreWeapon[DummyIndex] + 1;
			m_aBlockAssistRestoreWeapon[DummyIndex] = -1;
		}
	}

	m_AssistHasLethal = false;
	m_AssistGuaranteed = false;
	m_vAssistArc.clear();
	m_AssistDangerCid = -1;

	const int LocalCid = GameClient()->m_aLocalIds[DummyIndex];
	const int PartnerCid = Client()->DummyConnected() ? GameClient()->m_aLocalIds[!DummyIndex] : -1;
	if(LocalCid < 0 || LocalCid >= MAX_CLIENTS || !GameClient()->m_Snap.m_aCharacters[LocalCid].m_Active)
	{
		ApplyCache();
		return;
	}

	const CCharacterCore &LocalChar = GameClient()->m_aClients[LocalCid].m_Predicted;
	if(!m_aAiPlanner[DummyIndex].IsMapLoadedFor(Collision()))
	{
		const char *pMap = Client()->ServerInfo().m_aMap;
		m_aAiPlanner[DummyIndex].OnMapLoad(Collision(), (pMap && pMap[0]) ? pMap : m_aCurrentMap);
	}

	int LocalFrzTicks = 0;
	bool LocalInFrz = false;
	const bool LocalFrozen = GetPlayerFreezeState(LocalCid, &LocalFrzTicks, &LocalInFrz) || LocalChar.m_DeepFrozen;

	// Allow active Copy Love Box TubeCross to continue while frozen mid-tube (crossing.ts:466)
	if(LocalFrozen)
	{
		if(g_Config.m_ClArgonBlockTubeCross && !LocalChar.m_DeepFrozen && m_aAiPlanner[DummyIndex].IsCrossingActive())
		{
			const SArgonWbDef &Wb = m_aAiPlanner[DummyIndex].WbDef();
			float MidX = (Wb.m_Left.m_HasCrossing && Wb.m_Right.m_HasCrossing) ? ((float)(Wb.m_Left.m_Chamber.m_X0 + Wb.m_Right.m_Chamber.m_X1) * 16.0f) : (117.0f * 32.0f);
			int Side = Wb.m_OneSidedRight ? 1 : ((LocalChar.m_Pos.x < MidX) ? -1 : 1);
			CNetObj_PlayerInput TubeOut = *pInput;
			if(m_aAiPlanner[DummyIndex].AssistTubeCrossing(Collision(), LocalChar.m_Tuning, LocalChar, Side, CurTick, *pInput, TubeOut, true, LocalFrzTicks))
			{
				Cache.m_SetDir = true;
				Cache.m_Dir = TubeOut.m_Direction;
				Cache.m_SetJump = true;
				Cache.m_Jump = TubeOut.m_Jump;
				Cache.m_SetHook = true;
				Cache.m_Hook = TubeOut.m_Hook;
				Cache.m_SetAim = true;
				Cache.m_TargetX = TubeOut.m_TargetX;
				Cache.m_TargetY = TubeOut.m_TargetY;
			}
		}
		ApplyCache();
		return;
	}

	const int LocalTeam = GameClient()->m_Teams.Team(LocalCid);
	const bool VisualsOn = (g_Config.m_ClArgonBlockAssistVisuals != 0);

	auto IsValidEnemy = [&](int Cid) -> bool {
		if(Cid < 0 || Cid >= MAX_CLIENTS || Cid == LocalCid || Cid == PartnerCid)
			return false;
		if(!GameClient()->m_Snap.m_aCharacters[Cid].m_Active)
			return false;
		if(GameClient()->m_aClients[Cid].m_Team == TEAM_SPECTATORS)
			return false;
		if(LocalTeam > 0 && GameClient()->m_Teams.SameTeam(LocalCid, Cid))
			return false;
		if(IsTeamPlayer(Cid))
			return false;
		if(!IsWarPlayer(Cid) && GameClient()->m_aClients[Cid].m_Friend)
			return false;
		return !GameClient()->m_aClients[Cid].m_Predicted.m_Solo;
	};

	auto TriggerHammerAt = [&](vec2 TargetPos) {
		int CurWeap = LocalChar.m_ActiveWeapon;
		if(CurWeap != WEAPON_HAMMER && m_aBlockAssistRestoreWeapon[DummyIndex] < 0)
		{
			m_aBlockAssistRestoreWeapon[DummyIndex] = CurWeap;
			m_aBlockAssistRestoreTimer[DummyIndex] = 2;
		}
		vec2 Dir = normalize(TargetPos - LocalChar.m_Pos);
		Cache.m_SetWeapon = true;
		Cache.m_WantedWeapon = WEAPON_HAMMER + 1;
		Cache.m_SetAim = true;
		Cache.m_TargetX = round_to_int(Dir.x * 260.0f);
		Cache.m_TargetY = round_to_int(Dir.y * 260.0f);
		pInput->m_Fire = (pInput->m_Fire + 1) | 1;
		m_aBlockAssistNeedRelease[DummyIndex] = true;
		m_aBlockAssistCooldown[DummyIndex] = 10;
	};

	// 1. No Accidental Unfreeze: ONLY block hammer when genuinely hitting a safely-frozen enemy AWAY from freeze
	// Never block when: holding hook (deliberate throw), enemy is right next to freeze (>= 0.72), enemy nearly thawed (<= 30t), or hit pushes into freeze!
	if(g_Config.m_ClArgonBlockNoAccidentalUnfreeze && (pInput->m_Fire & 1) != 0 && pInput->m_Hook == 0 && LocalChar.HookedPlayer() < 0)
	{
		int CurWeap = (pInput->m_WantedWeapon > 0) ? (pInput->m_WantedWeapon - 1) : LocalChar.m_ActiveWeapon;
		if(CurWeap == WEAPON_HAMMER)
		{
			vec2 Aim((float)pInput->m_TargetX, (float)pInput->m_TargetY);
			for(int i = 0; i < MAX_CLIENTS; ++i)
			{
				if(!IsValidEnemy(i))
					continue;
				const CCharacterCore &En = GameClient()->m_aClients[i].m_Predicted;
				int EnFrz = 0;
				bool EnInFrz = false;
				if(!GetPlayerFreezeState(i, &EnFrz, &EnInFrz) || En.m_DeepFrozen)
					continue;
				if(EnInFrz || EnFrz <= 30)
					continue;
				if(distance(LocalChar.m_Pos, En.m_Pos) > 74.0f)
					continue;
				if(m_aAiPlanner[DummyIndex].HazardNearness(En.m_Pos) >= 0.72f)
					continue;
				if(CArgonDdnetAiPlanner::HammerHitsTarget(LocalChar.m_Pos, En.m_Pos, Aim))
				{
					auto Sim = m_aAiPlanner[DummyIndex].SimulateHammerFreeze(Collision(), LocalChar.m_Tuning, LocalChar, En, 34, false, false);
					if(!Sim.m_WillFreeze)
					{
						Cache.m_CancelFire = true;
						break;
					}
				}
			}
		}
	}

	// 2. Anti-Hook Counter: enemy hooked us and is pulling us toward freeze
	if(g_Config.m_ClArgonBlockAntiHook)
	{
		for(int i = 0; i < MAX_CLIENTS; ++i)
		{
			if(!IsValidEnemy(i))
				continue;
			const CCharacterCore &En = GameClient()->m_aClients[i].m_Predicted;
			if(En.HookedPlayer() != LocalCid)
				continue;

			auto SelfFlight = m_aAiPlanner[DummyIndex].SimulateFlightFreeze(Collision(), LocalChar, 18, false, false);
			bool DangerPull = SelfFlight.m_WillFreeze || (m_aAiPlanner[DummyIndex].HazardNearness(LocalChar.m_Pos) > 0.70f);
			if(!DangerPull)
				continue;

			float Dist = distance(LocalChar.m_Pos, En.m_Pos);
			if(Dist <= 68.0f && !LocalChar.m_HammerHitDisabled && m_aBlockAssistCooldown[DummyIndex] <= 0)
			{
				TriggerHammerAt(En.m_Pos);
				ApplyCache();
				return;
			}
			else if(SelfFlight.m_WillFreeze && SelfFlight.m_TicksToFreeze <= 10)
			{
				Cache.m_SetJump = true;
				Cache.m_Jump = 1;
				Cache.m_SetDir = true;
				Cache.m_Dir = (LocalChar.m_Pos.x >= SelfFlight.m_FreezePos.x) ? 1 : -1;
			}
		}
	}

	// Latch hook release after AutoThrow until user physically releases RMB so DDNet NEVER spams re-hooks!
	if(pInput->m_Hook == 0)
		m_aAutoThrowHoldRelease[DummyIndex] = false;
	else if(m_aAutoThrowHoldRelease[DummyIndex])
	{
		Cache.m_SetHook = true;
		Cache.m_Hook = 0;
	}

	// 3. Auto Hook Throw / Hook+Hammer Combo when WE are hooking an enemy
	if(g_Config.m_ClArgonBlockAutoThrow && pInput->m_Hook != 0 && (pInput->m_Fire & 1) == 0 && !m_aAutoThrowHoldRelease[DummyIndex])
	{
		int Hooked = LocalChar.HookedPlayer();
		if(IsValidEnemy(Hooked))
		{
			const CCharacterCore &En = GameClient()->m_aClients[Hooked].m_Predicted;
			int EnFrz = 0;
			bool EnInFrz = false;
			if(!GetPlayerFreezeState(Hooked, &EnFrz, &EnInFrz) && !En.m_DeepFrozen)
			{
				float Dist = distance(LocalChar.m_Pos, En.m_Pos);
				if(Dist <= 68.0f && !LocalChar.m_HammerHitDisabled && m_aBlockAssistCooldown[DummyIndex] <= 0)
				{
					auto Combo = m_aAiPlanner[DummyIndex].SimulateHammerFreeze(Collision(), LocalChar.m_Tuning, LocalChar, En, 24, true, VisualsOn);
					if(Combo.m_Guaranteed && Combo.m_TicksToFreeze <= 16)
					{
						if(VisualsOn)
						{
							m_AssistHasLethal = true;
							m_AssistGuaranteed = true;
							m_AssistFreezePos = Combo.m_FreezePos;
							m_vAssistArc = std::move(Combo.m_vArc);
						}
						m_aAutoThrowHoldRelease[DummyIndex] = true;
						Cache.m_SetHook = true;
						Cache.m_Hook = 0;
						TriggerHammerAt(En.m_Pos);
						ApplyCache();
						return;
					}
				}
				if(length(En.m_Vel) > 6.5f)
				{
					auto ThrowSim = m_aAiPlanner[DummyIndex].SimulateFlightFreeze(Collision(), En, 14, true, VisualsOn);
					if(ThrowSim.m_Guaranteed && ThrowSim.m_TicksToFreeze <= 6)
					{
						if(VisualsOn)
						{
							m_AssistHasLethal = true;
							m_AssistGuaranteed = true;
							m_AssistFreezePos = ThrowSim.m_FreezePos;
							m_vAssistArc = std::move(ThrowSim.m_vArc);
						}
						m_aAutoThrowHoldRelease[DummyIndex] = true;
						Cache.m_SetHook = true;
						Cache.m_Hook = 0;
						ApplyCache();
						return;
					}
				}
			}
		}
	}

	// 4. Auto Freeze Hammer + Lethal Enemy Threat Visuals (never hijack while hooking or manual firing)
	if(g_Config.m_ClArgonBlockKillHammer || VisualsOn)
	{
		int BestKillCid = -1;
		int BestKillTicks = 999;
		SArgonFreezeSimResult BestSim;

		for(int i = 0; i < MAX_CLIENTS; ++i)
		{
			if(!IsValidEnemy(i))
				continue;
			const CCharacterCore &En = GameClient()->m_aClients[i].m_Predicted;
			float Dist = distance(LocalChar.m_Pos, En.m_Pos);
			if(Dist > 110.0f)
				continue;

			int EnFrz = 0;
			bool EnInFrz = false;
			bool EnFrozen = GetPlayerFreezeState(i, &EnFrz, &EnInFrz) || En.m_DeepFrozen;

			if(VisualsOn && !EnFrozen && Dist <= 92.0f && m_AssistDangerCid < 0)
			{
				auto Threat = m_aAiPlanner[DummyIndex].SimulateHammerFreeze(Collision(), LocalChar.m_Tuning, En, LocalChar, 30, true, false);
				if(Threat.m_WillFreeze)
				{
					m_AssistDangerCid = i;
					m_AssistDangerPos = En.m_Pos;
				}
			}

			if(!EnFrozen && Dist <= 68.0f && !LocalChar.m_HammerHitDisabled)
			{
				auto Sim = m_aAiPlanner[DummyIndex].SimulateHammerFreeze(Collision(), LocalChar.m_Tuning, LocalChar, En, 35, true, VisualsOn);
				if(Sim.m_WillFreeze)
				{
					bool Better = (BestKillCid < 0) ||
						      (Sim.m_Guaranteed && !BestSim.m_Guaranteed) ||
						      (Sim.m_Guaranteed == BestSim.m_Guaranteed && Sim.m_TicksToFreeze < BestKillTicks);
					if(Better)
					{
						BestKillCid = i;
						BestKillTicks = Sim.m_TicksToFreeze;
						BestSim = std::move(Sim);
					}
				}
			}
		}

		if(BestKillCid >= 0)
		{
			if(VisualsOn)
			{
				m_AssistHasLethal = true;
				m_AssistGuaranteed = BestSim.m_Guaranteed;
				m_AssistFreezePos = BestSim.m_FreezePos;
				m_vAssistArc = std::move(BestSim.m_vArc);
			}
			if(g_Config.m_ClArgonBlockKillHammer && BestSim.m_Guaranteed &&
				pInput->m_Hook == 0 && (pInput->m_Fire & 1) == 0 &&
				m_aBlockAssistCooldown[DummyIndex] <= 0)
			{
				TriggerHammerAt(GameClient()->m_aClients[BestKillCid].m_Predicted.m_Pos);
				ApplyCache();
				return;
			}
		}
	}

	// Determine combat vs transit state
	float NearestEnemyDist = 1e9f;
	bool BeingHookedByEnemy = false;
	for(int i = 0; i < MAX_CLIENTS; ++i)
	{
		if(!IsValidEnemy(i))
			continue;
		const CCharacterCore &En = GameClient()->m_aClients[i].m_Predicted;
		float D = distance(LocalChar.m_Pos, En.m_Pos);
		if(D < NearestEnemyDist)
			NearestEnemyDist = D;
		if(En.HookedPlayer() == LocalCid)
			BeingHookedByEnemy = true;
	}
	const bool InTransit = m_aAiPlanner[DummyIndex].IsInTransitZone(LocalChar.m_Pos);
	const bool InCombat = BeingHookedByEnemy || (NearestEnemyDist < 380.0f);
	const bool LocalGrounded = Collision()->CheckPoint(LocalChar.m_Pos.x + 14.0f, LocalChar.m_Pos.y + 19.0f) ||
				   Collision()->CheckPoint(LocalChar.m_Pos.x - 14.0f, LocalChar.m_Pos.y + 19.0f);

	// 5. Auto Copy Love Box Freeze-Tube Crossing (only when player isn't manually hooking/jumping)
	if(g_Config.m_ClArgonBlockTubeCross && m_aAiPlanner[DummyIndex].HasWb() && (InTransit || m_aAiPlanner[DummyIndex].IsCrossingActive()))
	{
		if(pInput->m_Hook != 0 || pInput->m_Jump != 0)
		{
			m_aAiPlanner[DummyIndex].CancelCrossing();
		}
		else
		{
			const SArgonWbDef &Wb = m_aAiPlanner[DummyIndex].WbDef();
			int Side = 0;
			if(m_aAiPlanner[DummyIndex].IsCrossingActive())
			{
				float MidX = (Wb.m_Left.m_HasCrossing && Wb.m_Right.m_HasCrossing) ? ((float)(Wb.m_Left.m_Chamber.m_X0 + Wb.m_Right.m_Chamber.m_X1) * 16.0f) : (117.0f * 32.0f);
				Side = Wb.m_OneSidedRight ? 1 : ((LocalChar.m_Pos.x < MidX) ? -1 : 1);
				if(LocalGrounded && pInput->m_Direction == -Side)
				{
					m_aAiPlanner[DummyIndex].CancelCrossing();
					Side = 0;
				}
			}
			else if(pInput->m_Direction != 0)
			{
				Side = Wb.m_OneSidedRight ? 1 : pInput->m_Direction;
			}
			if(Side != 0)
			{
				CNetObj_PlayerInput TubeOut = *pInput;
				if(m_aAiPlanner[DummyIndex].AssistTubeCrossing(Collision(), LocalChar.m_Tuning, LocalChar, Side, CurTick, *pInput, TubeOut, false, 0))
				{
					Cache.m_SetDir = true;
					Cache.m_Dir = TubeOut.m_Direction;
					Cache.m_SetJump = true;
					Cache.m_Jump = TubeOut.m_Jump;
					Cache.m_SetHook = true;
					Cache.m_Hook = TubeOut.m_Hook;
					Cache.m_SetAim = true;
					Cache.m_TargetX = TubeOut.m_TargetX;
					Cache.m_TargetY = TubeOut.m_TargetY;
					ApplyCache();
					return;
				}
			}
		}
	}

	// Never fight player's movement outside combat or during spawn-to-WB transit!
	const bool AvoidHandlesSafety = (g_Config.m_ClArgonAvoidFreeze != 0) || m_aAvoidFreezeKeyHeld[DummyIndex];
	if(!InCombat || (m_aRespawnTransit[DummyIndex] && !BeingHookedByEnemy && NearestEnemyDist > 240.0f))
	{
		ApplyCache();
		return;
	}

	// 6. Edge Guard Assist: hold safe freeze ledge during exchanges unless AvoidFreeze handles it or player jumps/hooks
	if(!AvoidHandlesSafety && g_Config.m_ClArgonBlockEdgeGuard && pInput->m_Jump == 0 && pInput->m_Hook == 0 && pInput->m_Direction != 0 && LocalGrounded)
	{
		vec2 Front = LocalChar.m_Pos + vec2(pInput->m_Direction * 18.0f, 0.0f);
		vec2 EdgeBelow = LocalChar.m_Pos + vec2(pInput->m_Direction * 18.0f, 24.0f);
		vec2 DeepBelow = LocalChar.m_Pos + vec2(pInput->m_Direction * 22.0f, 44.0f);
		bool SolidBelow = Collision()->CheckPoint(EdgeBelow);
		if(IsFreezeAt(Front) || (!SolidBelow && (IsFreezeAt(EdgeBelow) || IsFreezeAt(DeepBelow))))
		{
			Cache.m_SetDir = true;
			Cache.m_Dir = 0;
		}
	}

	// 7. Lethal Hammer Auto-Dodge: step away first; only jump if guaranteed lethal threat, enemy holds ready hammer, safe overhead, and point-blank
	if(g_Config.m_ClArgonBlockHammerDodge)
	{
		for(int i = 0; i < MAX_CLIENTS; ++i)
		{
			if(!IsValidEnemy(i))
				continue;
			const CCharacterCore &En = GameClient()->m_aClients[i].m_Predicted;
			if(En.m_ActiveWeapon != WEAPON_HAMMER || En.m_HammerHitDisabled)
				continue;
			float Dist = distance(LocalChar.m_Pos, En.m_Pos);
			if(Dist > 68.0f)
				continue;
			int EnAtk = GameClient()->m_Snap.m_aCharacters[i].m_Cur.m_AttackTick;
			if(EnAtk > 0 && CurTick >= EnAtk && (CurTick - EnAtk) < 14)
				continue;
			int EnFrz = 0;
			bool EnInFrz = false;
			if(GetPlayerFreezeState(i, &EnFrz, &EnInFrz) || En.m_DeepFrozen)
				continue;
			vec2 ToUs = normalize(LocalChar.m_Pos - En.m_Pos);
			float EnAng = (float)En.m_Angle / 256.0f;
			vec2 EnAim(std::cos(EnAng), std::sin(EnAng));
			bool EnemyHookedUs = (En.HookedPlayer() == LocalCid);
			if(!EnemyHookedUs && dot(EnAim, ToUs) < 0.35f)
				continue;

			auto Threat = m_aAiPlanner[DummyIndex].SimulateHammerFreeze(Collision(), LocalChar.m_Tuning, En, LocalChar, 24, true, false);
			if(Threat.m_Guaranteed && Threat.m_TicksToFreeze <= 20)
			{
				int SafeDir = (LocalChar.m_Pos.x >= Threat.m_FreezePos.x) ? 1 : -1;
				Cache.m_SetDir = true;
				Cache.m_Dir = SafeDir;
				bool NeedJump = LocalGrounded && (Dist < 52.0f || EnemyHookedUs);
				bool SafeOverhead = !CheckFreezePath(LocalChar.m_Pos, LocalChar.m_Pos + vec2(0.0f, -128.0f));
				if(NeedJump && SafeOverhead && SimulatePath(LocalChar, SafeDir, 1, pInput->m_Hook, SafeDir, 0, 14) == -1)
				{
					Cache.m_SetJump = true;
					Cache.m_Jump = 1;
				}
				break;
			}
		}
	}

	// 8. Air-Strafe Freeze Dodge & 9. Auto Wall/Ceiling Rescue Hook (airborne in combat, never overrides player's hook)
	if(!AvoidHandlesSafety && !LocalGrounded && pInput->m_Hook == 0 && (g_Config.m_ClArgonBlockAirDodge || g_Config.m_ClArgonBlockWallSave))
	{
		auto FallSim = m_aAiPlanner[DummyIndex].SimulateFlightFreeze(Collision(), LocalChar, 22, false, false);
		if(FallSim.m_WillFreeze)
		{
			bool HasAirJump = ((LocalChar.m_Jumped & 2) == 0 && LocalChar.m_Jumps > 0);
			if(g_Config.m_ClArgonBlockAirDodge)
			{
				int SafeDir = (LocalChar.m_Pos.x >= FallSim.m_FreezePos.x) ? 1 : -1;
				Cache.m_SetDir = true;
				Cache.m_Dir = SafeDir;
				if(HasAirJump && FallSim.m_TicksToFreeze <= 11)
				{
					int StrafeHit = SimulatePath(LocalChar, SafeDir, 0, 0, SafeDir, 0, 20);
					if(StrafeHit != -1)
					{
						int JumpHit = SimulatePath(LocalChar, SafeDir, 1, 0, SafeDir, 0, 20);
						if(JumpHit == -1 || JumpHit > StrafeHit + 3)
						{
							Cache.m_SetJump = true;
							Cache.m_Jump = 1;
						}
					}
				}
			}
			if(g_Config.m_ClArgonBlockWallSave && LocalChar.m_HookState == HOOK_IDLE && !HasAirJump && FallSim.m_TicksToFreeze <= 10)
			{
				int Hx = 0, Hy = 0, HDir = 0;
				if(m_aAiPlanner[DummyIndex].FindWallRescueHook(Collision(), LocalChar, FallSim.m_FreezePos, &Hx, &Hy, &HDir))
				{
					Cache.m_SetAim = true;
					Cache.m_TargetX = Hx;
					Cache.m_TargetY = Hy;
					Cache.m_SetHook = true;
					Cache.m_Hook = 1;
					Cache.m_SetDir = true;
					Cache.m_Dir = HDir;
				}
			}
		}
	}

	// 10. DDNet-AI Freeze Shield (Guard()): ONLY when AvoidFreeze is OFF and player isn't jumping/hooking manually!
	if(!AvoidHandlesSafety && g_Config.m_ClArgonBlockFreezeShield && !InTransit && !m_aRespawnTransit[DummyIndex] &&
		pInput->m_Jump == 0 && pInput->m_Hook == 0 && LocalChar.HookedPlayer() < 0)
	{
		CNetObj_PlayerInput CurIn = *pInput;
		if(Cache.m_SetDir)
			CurIn.m_Direction = Cache.m_Dir;
		if(Cache.m_SetJump)
			CurIn.m_Jump = Cache.m_Jump;
		if(Cache.m_SetHook)
			CurIn.m_Hook = Cache.m_Hook;
		CNetObj_PlayerInput Safe = m_aAiPlanner[DummyIndex].Guard(Collision(), LocalChar.m_Tuning, LocalChar, CurIn, CurIn);
		if(Safe.m_Direction != CurIn.m_Direction)
		{
			Cache.m_SetDir = true;
			Cache.m_Dir = Safe.m_Direction;
		}
		if(Safe.m_Jump != CurIn.m_Jump)
		{
			Cache.m_SetJump = true;
			Cache.m_Jump = Safe.m_Jump;
		}
		if(Safe.m_Hook && !CurIn.m_Hook)
		{
			Cache.m_SetHook = true;
			Cache.m_Hook = 1;
			Cache.m_SetAim = true;
			Cache.m_TargetX = Safe.m_TargetX;
			Cache.m_TargetY = Safe.m_TargetY;
		}
	}

	ApplyCache();
}

void CArgon::RenderBlockAssist()
{
	if(!g_Config.m_ClArgonBlockAssistVisuals)
		return;

	Graphics()->TextureClear();

	// 1. Predicted freeze-throw / kill-hammer trajectory arc (Green = guaranteed, Yellow = escapable)
	if(m_AssistHasLethal && m_vAssistArc.size() >= 2)
	{
		static std::vector<IGraphics::CLineItem> s_vLines;
		s_vLines.clear();
		for(size_t i = 0; i + 1 < m_vAssistArc.size(); ++i)
			s_vLines.emplace_back(m_vAssistArc[i], m_vAssistArc[i + 1]);

		ColorRGBA ArcCol = m_AssistGuaranteed ? ColorRGBA(0.15f, 1.0f, 0.45f, 0.95f) : ColorRGBA(1.0f, 0.85f, 0.15f, 0.80f);
		Graphics()->LinesBegin();
		Graphics()->SetColor(ArcCol);
		Graphics()->LinesDraw(s_vLines.data(), s_vLines.size());
		Graphics()->LinesEnd();

		// Landing X marker at predicted freeze tile
		s_vLines.clear();
		vec2 P = m_AssistFreezePos;
		s_vLines.emplace_back(P + vec2(-10.0f, -10.0f), P + vec2(10.0f, 10.0f));
		s_vLines.emplace_back(P + vec2(-10.0f, 10.0f), P + vec2(10.0f, -10.0f));
		Graphics()->LinesBegin();
		Graphics()->SetColor(ArcCol);
		Graphics()->LinesDraw(s_vLines.data(), s_vLines.size());
		Graphics()->LinesEnd();
	}

	// 2. Red danger ring around enemy whose hammer would throw US into freeze
	if(m_AssistDangerCid >= 0)
	{
		static std::vector<IGraphics::CLineItem> s_vRing;
		s_vRing.clear();
		const int Segs = 24;
		const float Pulse = 30.0f + 4.0f * std::sin((float)Client()->LocalTime() * 14.0f);
		for(int i = 0; i < Segs; ++i)
		{
			float A0 = (float)i / (float)Segs * 2.0f * pi;
			float A1 = (float)(i + 1) / (float)Segs * 2.0f * pi;
			s_vRing.emplace_back(
				m_AssistDangerPos + vec2(std::cos(A0) * Pulse, std::sin(A0) * Pulse),
				m_AssistDangerPos + vec2(std::cos(A1) * Pulse, std::sin(A1) * Pulse));
		}
		Graphics()->LinesBegin();
		Graphics()->SetColor(ColorRGBA(1.0f, 0.2f, 0.2f, 0.95f));
		Graphics()->LinesDraw(s_vRing.data(), s_vRing.size());
		Graphics()->LinesEnd();
	}
}

void CArgon::ConKeyBlockBot(IConsole::IResult *pResult, void *pUserData)
{
	if(pResult->GetInteger(0))
	{
		ConBlockBot(pResult, pUserData);
	}
}

void CArgon::ConBlockBot(IConsole::IResult *pResult, void *pUserData)
{
	CArgon *pThis = static_cast<CArgon *>(pUserData);
	g_Config.m_ClArgonBlockBot ^= 1;
	char aBuf[128];
	str_format(aBuf, sizeof(aBuf), "Blocker Bot (Main): %s", g_Config.m_ClArgonBlockBot ? "ENABLED" : "DISABLED");
	pThis->Notify(aBuf, g_Config.m_ClArgonBlockBot ? ColorRGBA(0.4f, 1.0f, 0.4f, 1.0f) : ColorRGBA(1.0f, 0.4f, 0.4f, 1.0f));
}

void CArgon::ConClearBlockLearning(IConsole::IResult *pResult, void *pUserData)
{
	CArgon *pThis = static_cast<CArgon *>(pUserData);
	int Count = (int)pThis->m_vLearnedBlockManeuvers.size();
	pThis->m_vLearnedBlockManeuvers.clear();
	char aBuf[128];
	str_format(aBuf, sizeof(aBuf), "Cleared %d learned freeze throw patterns.", Count);
	pThis->Notify(aBuf, ColorRGBA(0.4f, 0.9f, 1.0f, 1.0f));
}

void CArgon::ConBlockLearningInfo(IConsole::IResult *pResult, void *pUserData)
{
	CArgon *pThis = static_cast<CArgon *>(pUserData);
	char aBuf[256];
	str_format(aBuf, sizeof(aBuf), "=== Block Learning Telemetry ('%s') ===",
		pThis->m_aCurrentMap[0] ? pThis->m_aCurrentMap : "current");
	pThis->Notify(aBuf, ColorRGBA(0.4f, 0.9f, 1.0f, 1.0f));
	pThis->GameClient()->m_Chat.AddColoredLine(aBuf, ColorRGBA(0.4f, 0.9f, 1.0f, 1.0f));

	int Count = 0;
	for(const auto &Maneuver : pThis->m_vLearnedBlockManeuvers)
	{
		if(pThis->m_aCurrentMap[0] && Maneuver.m_aMap[0] && str_comp(pThis->m_aCurrentMap, Maneuver.m_aMap) != 0)
			continue;
		Count++;
		if(Count <= 6)
		{
			char aDetail[256];
			str_format(aDetail, sizeof(aDetail), "#%d: Chance %.0f%% (%d/%d) | Hold %dt | RelDist %.0fpx | FlingSpd %.1f | Footwork (%.0f, %.0f)",
				Count, Maneuver.SuccessRate() * 100.0f, Maneuver.m_SuccessCount, Maneuver.m_AttemptCount,
				Maneuver.m_HookHoldTicks, Maneuver.m_HookReleaseDist, length(Maneuver.m_ThrowVel),
				Maneuver.m_RepositionOffset.x, Maneuver.m_RepositionOffset.y);
			pThis->GameClient()->m_Chat.AddColoredLine(aDetail, ColorRGBA(0.3f, 1.0f, 0.6f, 1.0f));
		}
	}
	str_format(aBuf, sizeof(aBuf), "Total active maneuvers for map: %d (Global in DB: %d)", Count, (int)pThis->m_vLearnedBlockManeuvers.size());
	pThis->GameClient()->m_Chat.AddColoredLine(aBuf, ColorRGBA(0.8f, 0.8f, 0.8f, 1.0f));
}

void CArgon::ConAddLearnedBlock(IConsole::IResult *pResult, void *pUserData)
{
	CArgon *pThis = static_cast<CArgon *>(pUserData);
	CBlockManeuver Maneuver;
	str_copy(Maneuver.m_aMap, pResult->GetString(0));
	Maneuver.m_PerchPos = vec2((float)pResult->GetInteger(1), (float)pResult->GetInteger(2));
	Maneuver.m_VictimPos = vec2((float)pResult->GetInteger(3), (float)pResult->GetInteger(4));
	Maneuver.m_FreezePos = vec2((float)pResult->GetInteger(5), (float)pResult->GetInteger(6));
	Maneuver.m_AnchorPos = vec2((float)pResult->GetInteger(7), (float)pResult->GetInteger(8));
	Maneuver.m_HadAnchor = pResult->GetInteger(9) != 0;
	Maneuver.m_Jumped = pResult->GetInteger(10) != 0;
	Maneuver.m_Hammered = pResult->GetInteger(11) != 0;
	Maneuver.m_SuccessCount = std::max(1, pResult->GetInteger(12));

	int NumArgs = pResult->NumArguments();
	Maneuver.m_AttemptCount = (NumArgs > 13) ? std::max(Maneuver.m_SuccessCount, pResult->GetInteger(13)) : Maneuver.m_SuccessCount;
	Maneuver.m_HookHoldTicks = (NumArgs > 14) ? std::max(2, pResult->GetInteger(14)) : 16;
	Maneuver.m_HookReleaseDist = (NumArgs > 15) ? (float)pResult->GetInteger(15) : 75.0f;
	Maneuver.m_ThrowAim = (NumArgs > 17) ? normalize(vec2((float)pResult->GetInteger(16) / 100.0f, (float)pResult->GetInteger(17) / 100.0f)) : normalize(Maneuver.m_FreezePos - Maneuver.m_VictimPos);
	Maneuver.m_ThrowVel = (NumArgs > 19) ? vec2((float)pResult->GetInteger(18) / 10.0f, (float)pResult->GetInteger(19) / 10.0f) : vec2(0, 0);
	Maneuver.m_RepositionOffset = (NumArgs > 21) ? vec2((float)pResult->GetInteger(20), (float)pResult->GetInteger(21)) : vec2(0, 0);
	Maneuver.m_HammerStrikeDist = (NumArgs > 22) ? (float)pResult->GetInteger(22) : 75.0f;
	Maneuver.m_HammerDelayTicks = (NumArgs > 23) ? pResult->GetInteger(23) : 0;
	Maneuver.m_VictimInitialVel = (NumArgs > 25) ? vec2((float)pResult->GetInteger(24) / 10.0f, (float)pResult->GetInteger(25) / 10.0f) : vec2(0, 0);
	Maneuver.m_AttackerVel = (NumArgs > 27) ? vec2((float)pResult->GetInteger(26) / 10.0f, (float)pResult->GetInteger(27) / 10.0f) : vec2(0, 0);
	Maneuver.m_FailCount = (NumArgs > 28) ? pResult->GetInteger(28) : 0;
	Maneuver.m_StrafingPattern = 0;
	Maneuver.m_LastSeenTick = 0;

	if(!pThis->IsHighQualityManeuver(Maneuver))
		return;

	for(auto &Existing : pThis->m_vLearnedBlockManeuvers)
	{
		if(str_comp(Existing.m_aMap, Maneuver.m_aMap) == 0 &&
			distance(Existing.m_VictimPos, Maneuver.m_VictimPos) < 64.0f &&
			distance(Existing.m_FreezePos, Maneuver.m_FreezePos) < 64.0f)
		{
			Existing.m_SuccessCount = std::max(Existing.m_SuccessCount, Maneuver.m_SuccessCount);
			Existing.m_AttemptCount = std::max(Existing.m_AttemptCount, Maneuver.m_AttemptCount);
			Existing.m_FailCount = std::min(Existing.m_FailCount, Maneuver.m_FailCount);
			return;
		}
	}
	if(pThis->m_vLearnedBlockManeuvers.size() < MAX_LEARNED_MANEUVERS)
		pThis->m_vLearnedBlockManeuvers.push_back(Maneuver);
}

void CArgon::ConPruneGarbage(IConsole::IResult *pResult, void *pUserData)
{
	CArgon *pThis = static_cast<CArgon *>(pUserData);
	int Before = (int)pThis->m_vLearnedBlockManeuvers.size();
	pThis->PruneGarbageManeuvers();
	int Pruned = Before - (int)pThis->m_vLearnedBlockManeuvers.size();
	char aBuf[128];
	str_format(aBuf, sizeof(aBuf), "Pruned %d junk/ineffective maneuvers (Active elite: %d).", Pruned, (int)pThis->m_vLearnedBlockManeuvers.size());
	pThis->Notify(aBuf, ColorRGBA(0.4f, 1.0f, 0.4f, 1.0f));
	pThis->GameClient()->m_Chat.AddColoredLine(aBuf, ColorRGBA(0.4f, 1.0f, 0.4f, 1.0f));
}

void CArgon::ConOpponentProfiles(IConsole::IResult *pResult, void *pUserData)
{
	CArgon *pThis = static_cast<CArgon *>(pUserData);
	char aBuf[256];
	str_format(aBuf, sizeof(aBuf), "=== Opponent Playstyle Profiles (%d tracked) ===", (int)pThis->m_vOpponentProfiles.size());
	pThis->GameClient()->m_Chat.AddColoredLine(aBuf, ColorRGBA(1.0f, 0.85f, 0.2f, 1.0f));

	int Shown = 0;
	for(const auto &Prof : pThis->m_vOpponentProfiles)
	{
		if(Prof.m_TimesEncountered < 5)
			continue;
		Shown++;
		if(Shown <= 8)
		{
			const char *pStyle = "Balanced";
			if(Prof.m_Aggression >= 0.58f)
				pStyle = "Rusher/Aggressive";
			else if(Prof.m_Aggression <= 0.35f)
				pStyle = "Camper/Defensive";
			else if(Prof.m_JumpFrequency >= 0.45f)
				pStyle = "Jumper/Acrobat";

			char aDetail[256];
			str_format(aDetail, sizeof(aDetail), "[%s] Aggr: %.0f%% | Jump: %.0f%% | Hammer: %.0f%% | W/L: %d-%d | Style: %s",
				Prof.m_aName, Prof.m_Aggression * 100.0f, Prof.m_JumpFrequency * 100.0f,
				Prof.m_HammerPref * 100.0f, Prof.m_TimesWeFrozeThem, Prof.m_TimesFrozenUs, pStyle);
			pThis->GameClient()->m_Chat.AddColoredLine(aDetail, ColorRGBA(0.9f, 0.9f, 0.9f, 1.0f));
		}
	}
	if(Shown == 0)
	{
		pThis->GameClient()->m_Chat.AddColoredLine("No established player profiles yet. Fight players to gather telemetry!", ColorRGBA(0.7f, 0.7f, 0.7f, 1.0f));
	}
}

void CArgon::ConClearOpponentProfiles(IConsole::IResult *pResult, void *pUserData)
{
	CArgon *pThis = static_cast<CArgon *>(pUserData);
	int Count = (int)pThis->m_vOpponentProfiles.size();
	pThis->m_vOpponentProfiles.clear();
	char aBuf[128];
	str_format(aBuf, sizeof(aBuf), "Cleared %d opponent playstyle profiles.", Count);
	pThis->Notify(aBuf, ColorRGBA(0.4f, 0.9f, 1.0f, 1.0f));
}

void CArgon::ConClearDangerZones(IConsole::IResult *pResult, void *pUserData)
{
	CArgon *pThis = static_cast<CArgon *>(pUserData);
	int Count = (int)pThis->m_vLearnedDangerZones.size();
	pThis->m_vLearnedDangerZones.clear();
	char aBuf[128];
	str_format(aBuf, sizeof(aBuf), "Cleared %d learned danger zones / mistakes.", Count);
	pThis->Notify(aBuf, ColorRGBA(0.4f, 0.9f, 1.0f, 1.0f));
}

void CArgon::ConDangerInfo(IConsole::IResult *pResult, void *pUserData)
{
	CArgon *pThis = static_cast<CArgon *>(pUserData);
	char aBuf[256];
	str_format(aBuf, sizeof(aBuf), "=== Danger Zones / Mistake Analysis ('%s') ===",
		pThis->m_aCurrentMap[0] ? pThis->m_aCurrentMap : "current");
	pThis->Notify(aBuf, ColorRGBA(1.0f, 0.3f, 0.3f, 1.0f));
	pThis->GameClient()->m_Chat.AddColoredLine(aBuf, ColorRGBA(1.0f, 0.3f, 0.3f, 1.0f));

	int Count = 0;
	for(const auto &Danger : pThis->m_vLearnedDangerZones)
	{
		if(pThis->m_aCurrentMap[0] && Danger.m_aMap[0] && str_comp(pThis->m_aCurrentMap, Danger.m_aMap) != 0)
			continue;
		Count++;
		if(Count <= 6)
		{
			char aDetail[256];
			str_format(aDetail, sizeof(aDetail), "#%d: Deaths: %d | Spot (%.0f, %.0f) -> Freeze (%.0f, %.0f) | Killer: %s",
				Count, Danger.m_OccurrenceCount,
				Danger.m_VulnerablePos.x, Danger.m_VulnerablePos.y,
				Danger.m_FreezeLanding.x, Danger.m_FreezeLanding.y,
				Danger.m_aKillerName[0] ? Danger.m_aKillerName : "unknown");
			pThis->GameClient()->m_Chat.AddColoredLine(aDetail, ColorRGBA(1.0f, 0.5f, 0.4f, 1.0f));
		}
	}
	str_format(aBuf, sizeof(aBuf), "Total active danger zones for map: %d (Global in DB: %d)", Count, (int)pThis->m_vLearnedDangerZones.size());
	pThis->GameClient()->m_Chat.AddColoredLine(aBuf, ColorRGBA(0.8f, 0.8f, 0.8f, 1.0f));
}

void CArgon::ConAddDangerZone(IConsole::IResult *pResult, void *pUserData)
{
	CArgon *pThis = static_cast<CArgon *>(pUserData);
	CDangerZone Danger;
	str_copy(Danger.m_aMap, pResult->GetString(0));
	Danger.m_VulnerablePos = vec2((float)pResult->GetInteger(1), (float)pResult->GetInteger(2));
	Danger.m_ThreatPos = vec2((float)pResult->GetInteger(3), (float)pResult->GetInteger(4));
	Danger.m_FreezeLanding = vec2((float)pResult->GetInteger(5), (float)pResult->GetInteger(6));
	Danger.m_ThreatDir = (length(Danger.m_ThreatPos - Danger.m_VulnerablePos) > 0.01f) ? normalize(Danger.m_ThreatPos - Danger.m_VulnerablePos) : vec2(1, 0);
	Danger.m_OccurrenceCount = std::max(1, pResult->GetInteger(7));
	if(pResult->NumArguments() > 8)
		str_copy(Danger.m_aKillerName, pResult->GetString(8));
	else
		Danger.m_aKillerName[0] = '\0';
	Danger.m_LastDeathTick = 0;

	if(distance(Danger.m_VulnerablePos, Danger.m_FreezeLanding) < 26.0f || distance(Danger.m_VulnerablePos, Danger.m_ThreatPos) > 420.0f)
		return;

	for(auto &Existing : pThis->m_vLearnedDangerZones)
	{
		if(str_comp(Existing.m_aMap, Danger.m_aMap) == 0 &&
			distance(Existing.m_VulnerablePos, Danger.m_VulnerablePos) < 64.0f)
		{
			Existing.m_OccurrenceCount = std::max(Existing.m_OccurrenceCount, Danger.m_OccurrenceCount);
			return;
		}
	}
	if(pThis->m_vLearnedDangerZones.size() < MAX_DANGER_ZONES)
		pThis->m_vLearnedDangerZones.push_back(Danger);
}

void CArgon::ConfigSaveCallback(IConfigManager *pConfigManager, void *pUserData)
{
	CArgon *pThis = static_cast<CArgon *>(pUserData);
	if(!pThis || !pConfigManager)
		return;

	// Prune garbage before serializing to disk so file stays clean
	pThis->PruneGarbageManeuvers();

	char aLine[512];
	for(const auto &Maneuver : pThis->m_vLearnedBlockManeuvers)
	{
		str_format(aLine, sizeof(aLine), "argon_add_learned_block \"%s\" %d %d %d %d %d %d %d %d %d %d %d %d %d %d %d %d %d %d %d %d %d %d %d %d %d %d %d %d",
			Maneuver.m_aMap[0] ? Maneuver.m_aMap : "default",
			(int)Maneuver.m_PerchPos.x, (int)Maneuver.m_PerchPos.y,
			(int)Maneuver.m_VictimPos.x, (int)Maneuver.m_VictimPos.y,
			(int)Maneuver.m_FreezePos.x, (int)Maneuver.m_FreezePos.y,
			(int)Maneuver.m_AnchorPos.x, (int)Maneuver.m_AnchorPos.y,
			Maneuver.m_HadAnchor ? 1 : 0,
			Maneuver.m_Jumped ? 1 : 0,
			Maneuver.m_Hammered ? 1 : 0,
			Maneuver.m_SuccessCount,
			Maneuver.m_AttemptCount,
			Maneuver.m_HookHoldTicks,
			(int)Maneuver.m_HookReleaseDist,
			(int)(Maneuver.m_ThrowAim.x * 100.0f), (int)(Maneuver.m_ThrowAim.y * 100.0f),
			(int)(Maneuver.m_ThrowVel.x * 10.0f), (int)(Maneuver.m_ThrowVel.y * 10.0f),
			(int)Maneuver.m_RepositionOffset.x, (int)Maneuver.m_RepositionOffset.y,
			(int)Maneuver.m_HammerStrikeDist, Maneuver.m_HammerDelayTicks,
			(int)(Maneuver.m_VictimInitialVel.x * 10.0f), (int)(Maneuver.m_VictimInitialVel.y * 10.0f),
			(int)(Maneuver.m_AttackerVel.x * 10.0f), (int)(Maneuver.m_AttackerVel.y * 10.0f),
			Maneuver.m_FailCount);
		pConfigManager->WriteLine(aLine, ConfigDomain::DDNET);
	}

	for(const auto &Danger : pThis->m_vLearnedDangerZones)
	{
		str_format(aLine, sizeof(aLine), "argon_add_danger_zone \"%s\" %d %d %d %d %d %d %d \"%s\"",
			Danger.m_aMap[0] ? Danger.m_aMap : "default",
			(int)Danger.m_VulnerablePos.x, (int)Danger.m_VulnerablePos.y,
			(int)Danger.m_ThreatPos.x, (int)Danger.m_ThreatPos.y,
			(int)Danger.m_FreezeLanding.x, (int)Danger.m_FreezeLanding.y,
			Danger.m_OccurrenceCount,
			Danger.m_aKillerName[0] ? Danger.m_aKillerName : "unknown");
		pConfigManager->WriteLine(aLine, ConfigDomain::DDNET);
	}
}

bool CArgon::IsHighQualityManeuver(const CBlockManeuver &Maneuver) const
{
	// 1. Distance sanity: victim must have moved into freeze (not already at freeze)
	float DistToFreeze = distance(Maneuver.m_VictimPos, Maneuver.m_FreezePos);
	if(DistToFreeze < 40.0f)
		return false;

	// 2. Grapple range sanity: attacker and victim must have been in hook reach
	float DistAtkToVic = distance(Maneuver.m_PerchPos, Maneuver.m_VictimPos);
	if(DistAtkToVic > 420.0f || DistAtkToVic < 15.0f)
		return false;

	// 3. Kinetic force validation: must have hammer or measurable impulse
	float ThrowSpeed = length(Maneuver.m_ThrowVel);
	if(!Maneuver.m_Hammered && ThrowSpeed < 1.8f && Maneuver.m_HookHoldTicks < 3)
		return false; // Accidental brush / slip, no deliberate throw!

	// 4. Glitch / teleport filter
	if(ThrowSpeed > 120.0f || length(Maneuver.m_AttackerVel) > 120.0f)
		return false;

	return true;
}

bool CArgon::IsLegitimateDangerZone(vec2 VulnerablePos, vec2 ThreatPos, vec2 FreezeLanding, int VictimCid, int AttackerCid) const
{
	if(AttackerCid < 0 || AttackerCid == VictimCid)
		return false; // Self-kill or environmental death, not enemy attack

	if(AttackerCid >= 0 && AttackerCid < MAX_CLIENTS && GameClient()->m_aClients[AttackerCid].m_Friend)
		return false; // Teammate/friend unfreeze assistance, not a threat

	float ThreatDist = distance(VulnerablePos, ThreatPos);
	if(ThreatDist > 420.0f)
		return false; // Threat was too far to have hooked/thrown

	float DropDist = distance(VulnerablePos, FreezeLanding);
	if(DropDist < 26.0f)
		return false; // Slipped directly into freeze, not dragged by enemy

	return true;
}

void CArgon::PruneGarbageManeuvers()
{
	for(auto it = m_vLearnedBlockManeuvers.begin(); it != m_vLearnedBlockManeuvers.end();)
	{
		bool IsJunk = false;
		if(!IsHighQualityManeuver(*it))
			IsJunk = true;
		else if(it->m_AttemptCount >= 4 && it->SuccessRate() < 0.22f)
			IsJunk = true;
		else if(it->m_FailCount >= 3 && it->m_SuccessCount <= 1)
			IsJunk = true;
		else if(it->QualityScore() < 8.0f && it->m_AttemptCount >= 3)
			IsJunk = true;

		if(IsJunk)
			it = m_vLearnedBlockManeuvers.erase(it);
		else
			++it;
	}

	if(m_vLearnedBlockManeuvers.size() > 180)
	{
		std::sort(m_vLearnedBlockManeuvers.begin(), m_vLearnedBlockManeuvers.end(),
			[](const CBlockManeuver &A, const CBlockManeuver &B) {
				return A.QualityScore() > B.QualityScore();
			});
		m_vLearnedBlockManeuvers.resize(180);
	}
}

CArgon::COpponentProfile *CArgon::GetOrCreateOpponentProfile(int ClientId)
{
	if(ClientId < 0 || ClientId >= MAX_CLIENTS)
		return nullptr;
	const char *pName = GameClient()->m_aClients[ClientId].m_aName;
	if(!pName || !pName[0])
		return nullptr;

	for(auto &Prof : m_vOpponentProfiles)
	{
		if(str_comp(Prof.m_aName, pName) == 0)
			return &Prof;
	}

	if(m_vOpponentProfiles.size() >= MAX_OPPONENT_PROFILES)
		m_vOpponentProfiles.erase(m_vOpponentProfiles.begin());

	COpponentProfile NewProf;
	str_copy(NewProf.m_aName, pName);
	NewProf.m_Aggression = 0.5f;
	NewProf.m_JumpFrequency = 0.25f;
	NewProf.m_HammerPref = 0.5f;
	NewProf.m_TimesEncountered = 1;
	NewProf.m_TimesFrozenUs = 0;
	NewProf.m_TimesWeFrozeThem = 0;
	NewProf.m_LastSeenTick = Client()->GameTick(g_Config.m_ClDummy);
	m_vOpponentProfiles.push_back(NewProf);
	return &m_vOpponentProfiles.back();
}

const CArgon::COpponentProfile *CArgon::FindOpponentProfile(const char *pName) const
{
	if(!pName || !pName[0])
		return nullptr;
	for(const auto &Prof : m_vOpponentProfiles)
	{
		if(str_comp(Prof.m_aName, pName) == 0)
			return &Prof;
	}
	return nullptr;
}

void CArgon::RecordManeuverOutcome(vec2 AttackerPos, vec2 VictimPos, bool Success, bool BotDied)
{
	for(auto &M : m_vLearnedBlockManeuvers)
	{
		if(m_aCurrentMap[0] && M.m_aMap[0] && str_comp(m_aCurrentMap, M.m_aMap) != 0)
			continue;

		if(distance(M.m_PerchPos, AttackerPos) < 130.0f || distance(M.m_VictimPos, VictimPos) < 130.0f)
		{
			M.m_AttemptCount++;
			if(Success)
			{
				M.m_SuccessCount++;
				if(M.m_FailCount > 0)
					M.m_FailCount--;
			}
			else
			{
				M.m_FailCount += BotDied ? 2 : 1;
			}
			return;
		}
	}
}

void CArgon::RecordLearnedAttempt(vec2 AttackerPos, vec2 VictimPos)
{
	for(auto &Existing : m_vLearnedBlockManeuvers)
	{
		if(m_aCurrentMap[0] && Existing.m_aMap[0] && str_comp(m_aCurrentMap, Existing.m_aMap) != 0)
			continue;

		if(distance(Existing.m_PerchPos, AttackerPos) < 180.0f || distance(Existing.m_VictimPos, VictimPos) < 180.0f)
		{
			Existing.m_AttemptCount++;
			return;
		}
	}
}

void CArgon::UpdateBlockLearning()
{
	if(!g_Config.m_ClArgonBlockLearning)
		return;

	if(Client()->State() != IClient::STATE_ONLINE || !CollisionIsValid())
		return;

	int64_t CurrentTick = Client()->GameTick(g_Config.m_ClDummy);

	// 1. Record current snapshot sample for all active players
	for(int i = 0; i < MAX_CLIENTS; ++i)
	{
		if(!GameClient()->m_Snap.m_aCharacters[i].m_Active)
		{
			m_aPlayerHistory[i].clear();
			m_aPrevPlayerFrozen[i] = false;
			continue;
		}

		const CCharacterCore &Char = GameClient()->m_aClients[i].m_Predicted;
		bool IsFrozen = GetPlayerFreezeState(i);

		CPlayerBlockSample Sample;
		Sample.m_Pos = Char.m_Pos;
		Sample.m_Vel = Char.m_Vel;
		Sample.m_Aim = direction(GameClient()->m_Snap.m_aCharacters[i].m_Cur.m_Angle / 256.0f);
		Sample.m_HookState = Char.m_HookState;
		Sample.m_HookPos = Char.m_HookPos;
		Sample.m_HookedPlayer = Char.HookedPlayer();
		Sample.m_Jumped = Char.m_Jumped;
		Sample.m_Weapon = Char.m_ActiveWeapon;
		Sample.m_InFreeze = IsFrozen;
		Sample.m_Tick = CurrentTick;

		// Calculate consecutive ticks hook has been attached
		Sample.m_HookHoldTicks = 0;
		if(Sample.m_HookedPlayer >= 0 && !m_aPlayerHistory[i].empty())
		{
			const auto &PrevSample = m_aPlayerHistory[i].back();
			if(PrevSample.m_HookedPlayer == Sample.m_HookedPlayer)
				Sample.m_HookHoldTicks = PrevSample.m_HookHoldTicks + 1;
			else
				Sample.m_HookHoldTicks = 1;
		}

		int CurAtk = GameClient()->m_Snap.m_aCharacters[i].m_Cur.m_AttackTick;
		int PrevAtk = GameClient()->m_Snap.m_aCharacters[i].m_Prev.m_AttackTick;
		bool FiredHammer = (Char.m_ActiveWeapon == WEAPON_HAMMER && CurAtk != PrevAtk);
		Sample.m_HammerFired = FiredHammer;

		int LocalMain = GameClient()->m_Snap.m_LocalClientId;
		int LocalDummy = Client()->DummyConnected() ? GameClient()->m_aLocalIds[g_Config.m_ClDummy] : -1;
		if(i != LocalMain && i != LocalDummy)
		{
			COpponentProfile *pProf = GetOrCreateOpponentProfile(i);
			if(pProf)
			{
				pProf->m_TimesEncountered++;
				pProf->m_LastSeenTick = CurrentTick;

				vec2 MyPos = GameClient()->m_aClients[LocalMain].m_Predicted.m_Pos;
				vec2 DeltaToMe = MyPos - Char.m_Pos;
				float Charging = 0.0f;
				if(length(DeltaToMe) > 1.0f && length(Char.m_Vel) > 1.0f)
				{
					float Dot = dot(normalize(Char.m_Vel), normalize(DeltaToMe));
					Charging = std::clamp(Dot, 0.0f, 1.0f);
				}
				pProf->m_Aggression = pProf->m_Aggression * 0.98f + Charging * 0.02f;

				bool Airborne = (Char.m_Jumped != 0 || distance(Char.m_Pos, Char.m_HookPos) > 10.0f);
				pProf->m_JumpFrequency = pProf->m_JumpFrequency * 0.98f + (Airborne ? 1.0f : 0.0f) * 0.02f;

				pProf->m_HammerPref = pProf->m_HammerPref * 0.98f + (FiredHammer ? 1.0f : 0.0f) * 0.02f;
			}
		}

		m_aPlayerHistory[i].push_back(Sample);
		if(m_aPlayerHistory[i].size() > SAMPLE_HISTORY_SIZE)
		{
			m_aPlayerHistory[i].erase(m_aPlayerHistory[i].begin());
		}

		// Track active grapples in real time
		if(Sample.m_HookedPlayer >= 0 && Sample.m_HookedPlayer < MAX_CLIENTS && Sample.m_HookedPlayer != i &&
			GameClient()->m_Snap.m_aCharacters[Sample.m_HookedPlayer].m_Active)
		{
			int VicId = Sample.m_HookedPlayer;
			const CCharacterCore &VicChar = GameClient()->m_aClients[VicId].m_Predicted;
			CActiveGrapple *pGrapple = nullptr;
			for(auto &G : m_vActiveGrapples)
			{
				if(G.m_AttackerCid == i && G.m_VictimCid == VicId && !G.m_Released)
				{
					pGrapple = &G;
					break;
				}
			}
			if(!pGrapple)
			{
				CActiveGrapple NewG;
				NewG.m_AttackerCid = i;
				NewG.m_VictimCid = VicId;
				NewG.m_AttackerStartPos = Char.m_Pos;
				NewG.m_VictimStartPos = VicChar.m_Pos;
				NewG.m_LastAttackerPos = Char.m_Pos;
				NewG.m_LastVictimPos = VicChar.m_Pos;
				NewG.m_LastAttackerAim = Sample.m_Aim;
				NewG.m_LastVictimVel = VicChar.m_Vel;
				NewG.m_VictimInitialVel = VicChar.m_Vel;
				NewG.m_AttackerInitialVel = Char.m_Vel;
				NewG.m_HoldTicks = 1;
				NewG.m_ReleaseTick = 0;
				NewG.m_Released = false;
				NewG.m_HadAnchor = false;
				NewG.m_AnchorPos = vec2(0, 0);
				NewG.m_Jumped = (Char.m_Jumped != 0);
				NewG.m_Hammered = FiredHammer;
				NewG.m_HammerStrikeDist = FiredHammer ? distance(Char.m_Pos, VicChar.m_Pos) : 0.0f;
				NewG.m_HammerDelayTicks = FiredHammer ? 1 : 0;
				NewG.m_HammerTick = FiredHammer ? CurrentTick : -1;
				NewG.m_pUsedManeuver = nullptr;
				m_vActiveGrapples.push_back(NewG);
			}
			else
			{
				pGrapple->m_HoldTicks++;
				pGrapple->m_LastAttackerPos = Char.m_Pos;
				pGrapple->m_LastVictimPos = VicChar.m_Pos;
				pGrapple->m_LastAttackerAim = Sample.m_Aim;
				pGrapple->m_LastVictimVel = VicChar.m_Vel;
				if(Char.m_Jumped != 0)
					pGrapple->m_Jumped = true;

				if(FiredHammer)
				{
					pGrapple->m_Hammered = true;
					if(pGrapple->m_HammerTick < 0)
					{
						pGrapple->m_HammerStrikeDist = distance(Char.m_Pos, VicChar.m_Pos);
						pGrapple->m_HammerDelayTicks = pGrapple->m_HoldTicks;
						pGrapple->m_HammerTick = CurrentTick;
					}
				}
			}
		}

		// Detect transition: safe -> frozen
		if(!m_aPrevPlayerFrozen[i] && IsFrozen)
		{
			int Victim = i;
			vec2 VictimLandingFreeze = Char.m_Pos;

			bool VictimIsOurTee = (Victim == LocalMain || (LocalDummy >= 0 && Victim == LocalDummy));

			// First check matching active grapple
			int FoundGrappleIdx = -1;
			for(size_t g = 0; g < m_vActiveGrapples.size(); ++g)
			{
				if(m_vActiveGrapples[g].m_VictimCid == Victim &&
					CurrentTick - m_vActiveGrapples[g].m_ReleaseTick <= 125)
				{
					FoundGrappleIdx = (int)g;
					break;
				}
			}

			if(FoundGrappleIdx >= 0)
			{
				const auto &G = m_vActiveGrapples[FoundGrappleIdx];
				if(VictimIsOurTee)
				{
					// MISTAKE ANALYSIS / DANGER ZONE RECORDING:
					// Our bot or player was thrown into freeze by an opponent!
					if(G.m_AttackerCid != LocalMain && G.m_AttackerCid != LocalDummy)
					{
						RecordLearnedMistake(G.m_VictimStartPos, G.m_AttackerStartPos, VictimLandingFreeze,
							GameClient()->m_aClients[G.m_AttackerCid].m_aName, Victim, G.m_AttackerCid);
						COpponentProfile *pOpp = GetOrCreateOpponentProfile(G.m_AttackerCid);
						if(pOpp)
							pOpp->m_TimesFrozenUs++;
						RecordManeuverOutcome(G.m_VictimStartPos, G.m_AttackerStartPos, false, true);
					}
				}
				else
				{
					// SUCCESSFUL BLOCK RECORDING:
					bool WeWereAttacker = (G.m_AttackerCid == LocalMain || (LocalDummy >= 0 && G.m_AttackerCid == LocalDummy));
					if(WeWereAttacker)
					{
						RecordManeuverOutcome(G.m_AttackerStartPos, G.m_VictimStartPos, true, false);
						COpponentProfile *pOpp = GetOrCreateOpponentProfile(Victim);
						if(pOpp)
							pOpp->m_TimesWeFrozeThem++;
					}

					CBlockManeuver Maneuver;
					Maneuver.m_PerchPos = G.m_AttackerStartPos;
					Maneuver.m_VictimPos = G.m_VictimStartPos;
					Maneuver.m_FreezePos = VictimLandingFreeze;
					Maneuver.m_ThrowAim = G.m_LastAttackerAim;
					Maneuver.m_ThrowVel = G.m_LastVictimVel;
					Maneuver.m_RepositionOffset = G.m_LastAttackerPos - G.m_AttackerStartPos;
					Maneuver.m_HookHoldTicks = std::max(2, G.m_HoldTicks);
					Maneuver.m_HookReleaseDist = distance(G.m_LastAttackerPos, G.m_LastVictimPos);
					Maneuver.m_HammerStrikeDist = (G.m_HammerStrikeDist > 10.0f) ? G.m_HammerStrikeDist : distance(G.m_LastAttackerPos, G.m_LastVictimPos);
					Maneuver.m_HammerDelayTicks = G.m_HammerDelayTicks;
					Maneuver.m_VictimInitialVel = G.m_VictimInitialVel;
					Maneuver.m_AttackerVel = G.m_LastAttackerPos - G.m_AttackerStartPos;
					Maneuver.m_HadAnchor = G.m_HadAnchor;
					Maneuver.m_AnchorPos = G.m_AnchorPos;
					Maneuver.m_Jumped = G.m_Jumped;
					Maneuver.m_Hammered = G.m_Hammered;
					Maneuver.m_SuccessCount = 1;
					Maneuver.m_AttemptCount = 1;
					Maneuver.m_FailCount = 0;
					Maneuver.m_StrafingPattern = 0;
					Maneuver.m_LastSeenTick = CurrentTick;

					RecordLearnedManeuver(Maneuver, GameClient()->m_aClients[G.m_AttackerCid].m_aName);
				}
				m_vActiveGrapples.erase(m_vActiveGrapples.begin() + FoundGrappleIdx);
			}
			else
			{
				// Fallback to sample history search
				int BestAttacker = -1;
				int BestAttackerSampleIdx = -1;
				int BestVictimSampleIdx = -1;
				float BestPriority = 0.0f;

				for(int a = 0; a < MAX_CLIENTS; ++a)
				{
					if(a == Victim || !GameClient()->m_Snap.m_aCharacters[a].m_Active)
						continue;

					const auto &AttackerHist = m_aPlayerHistory[a];
					const auto &VictimHist = m_aPlayerHistory[Victim];
					if(AttackerHist.empty() || VictimHist.empty())
						continue;

					for(int s = (int)AttackerHist.size() - 1; s >= 0; --s)
					{
						const auto &ASample = AttackerHist[s];
						int MatchedVIdx = -1;
						for(int vs = (int)VictimHist.size() - 1; vs >= 0; --vs)
						{
							if(std::abs(VictimHist[vs].m_Tick - ASample.m_Tick) <= 2)
							{
								MatchedVIdx = vs;
								break;
							}
						}
						if(MatchedVIdx < 0)
							continue;

						const auto &VSample = VictimHist[MatchedVIdx];
						float Dist = distance(ASample.m_Pos, VSample.m_Pos);

						if(ASample.m_HookedPlayer == Victim)
						{
							float Priority = 1000.0f - (float)((int)AttackerHist.size() - 1 - s);
							if(Priority > BestPriority)
							{
								BestPriority = Priority;
								BestAttacker = a;
								BestAttackerSampleIdx = s;
								BestVictimSampleIdx = MatchedVIdx;
							}
							break;
						}
						else if(ASample.m_Weapon == WEAPON_HAMMER && Dist < 95.0f && length(VSample.m_Vel) > 2.5f)
						{
							float Priority = 500.0f - (float)((int)AttackerHist.size() - 1 - s);
							if(Priority > BestPriority)
							{
								BestPriority = Priority;
								BestAttacker = a;
								BestAttackerSampleIdx = s;
								BestVictimSampleIdx = MatchedVIdx;
							}
						}
					}
				}

				if(BestAttacker >= 0 && BestAttackerSampleIdx >= 0 && BestVictimSampleIdx >= 0)
				{
					const auto &AInit = m_aPlayerHistory[BestAttacker][BestAttackerSampleIdx];
					const auto &VInit = m_aPlayerHistory[Victim][BestVictimSampleIdx];
					const auto &ALast = m_aPlayerHistory[BestAttacker].back();
					const auto &VLast = m_aPlayerHistory[Victim].back();

					if(VictimIsOurTee)
					{
						if(BestAttacker != LocalMain && BestAttacker != LocalDummy)
						{
							RecordLearnedMistake(VInit.m_Pos, AInit.m_Pos, VictimLandingFreeze,
								GameClient()->m_aClients[BestAttacker].m_aName, Victim, BestAttacker);
							COpponentProfile *pOpp = GetOrCreateOpponentProfile(BestAttacker);
							if(pOpp)
								pOpp->m_TimesFrozenUs++;
							RecordManeuverOutcome(VInit.m_Pos, AInit.m_Pos, false, true);
						}
					}
					else
					{
						bool WeWereAttacker = (BestAttacker == LocalMain || (LocalDummy >= 0 && BestAttacker == LocalDummy));
						if(WeWereAttacker)
						{
							RecordManeuverOutcome(AInit.m_Pos, VInit.m_Pos, true, false);
							COpponentProfile *pOpp = GetOrCreateOpponentProfile(Victim);
							if(pOpp)
								pOpp->m_TimesWeFrozeThem++;
						}

						CBlockManeuver Maneuver;
						Maneuver.m_PerchPos = AInit.m_Pos;
						Maneuver.m_VictimPos = VInit.m_Pos;
						Maneuver.m_FreezePos = VictimLandingFreeze;
						Maneuver.m_ThrowAim = ALast.m_Aim;
						Maneuver.m_ThrowVel = VLast.m_Vel;
						Maneuver.m_RepositionOffset = ALast.m_Pos - AInit.m_Pos;
						Maneuver.m_HookHoldTicks = std::max(2, AInit.m_HookHoldTicks);
						Maneuver.m_HookReleaseDist = distance(ALast.m_Pos, VLast.m_Pos);
						Maneuver.m_HammerStrikeDist = distance(ALast.m_Pos, VLast.m_Pos);
						Maneuver.m_HammerDelayTicks = std::max(0, AInit.m_HookHoldTicks);
						Maneuver.m_VictimInitialVel = VInit.m_Vel;
						Maneuver.m_AttackerVel = ALast.m_Pos - AInit.m_Pos;
						Maneuver.m_HadAnchor = false;
						Maneuver.m_AnchorPos = vec2(0, 0);
						Maneuver.m_Jumped = (AInit.m_Jumped != 0);
						Maneuver.m_Hammered = (AInit.m_Weapon == WEAPON_HAMMER);
						Maneuver.m_SuccessCount = 1;
						Maneuver.m_AttemptCount = 1;
						Maneuver.m_FailCount = 0;
						Maneuver.m_StrafingPattern = 0;
						Maneuver.m_LastSeenTick = CurrentTick;

						for(const auto &ASamp : m_aPlayerHistory[BestAttacker])
						{
							if(ASamp.m_HookState == HOOK_GRABBED && ASamp.m_HookedPlayer == -1)
							{
								Maneuver.m_HadAnchor = true;
								Maneuver.m_AnchorPos = ASamp.m_HookPos;
								break;
							}
							if(ASamp.m_Jumped != 0)
								Maneuver.m_Jumped = true;
						}

						RecordLearnedManeuver(Maneuver, GameClient()->m_aClients[BestAttacker].m_aName);
					}
				}
			}
		}

		m_aPrevPlayerFrozen[i] = IsFrozen;
	}

	// 2. Check released grapples
	for(auto &G : m_vActiveGrapples)
	{
		if(!G.m_Released)
		{
			bool StillHooking = (GameClient()->m_Snap.m_aCharacters[G.m_AttackerCid].m_Active &&
					     GameClient()->m_aClients[G.m_AttackerCid].m_Predicted.HookedPlayer() == G.m_VictimCid);
			if(!StillHooking)
			{
				G.m_Released = true;
				G.m_ReleaseTick = CurrentTick;
			}
		}
	}

	// 3. Expired grapples where victim did NOT fall into freeze -> Failed Attempt!
	for(size_t g = 0; g < m_vActiveGrapples.size();)
	{
		if(m_vActiveGrapples[g].m_Released && CurrentTick - m_vActiveGrapples[g].m_ReleaseTick > 125)
		{
			int LocalMain = GameClient()->m_Snap.m_LocalClientId;
			int LocalDummy = Client()->DummyConnected() ? GameClient()->m_aLocalIds[g_Config.m_ClDummy] : -1;
			bool WeWereAttacker = (m_vActiveGrapples[g].m_AttackerCid == LocalMain || (LocalDummy >= 0 && m_vActiveGrapples[g].m_AttackerCid == LocalDummy));
			if(WeWereAttacker)
			{
				RecordManeuverOutcome(m_vActiveGrapples[g].m_AttackerStartPos, m_vActiveGrapples[g].m_VictimStartPos, false, false);
			}

			RecordLearnedAttempt(m_vActiveGrapples[g].m_AttackerStartPos, m_vActiveGrapples[g].m_VictimStartPos);
			m_vActiveGrapples.erase(m_vActiveGrapples.begin() + g);
		}
		else
		{
			++g;
		}
	}
}

void CArgon::RecordLearnedManeuver(const CBlockManeuver &Maneuver, const char *pAttackerName)
{
	if(!IsHighQualityManeuver(Maneuver))
		return;

	CBlockManeuver NewManeuver = Maneuver;
	str_copy(NewManeuver.m_aMap, m_aCurrentMap[0] ? m_aCurrentMap : "default");
	if(NewManeuver.m_AttemptCount < NewManeuver.m_SuccessCount)
		NewManeuver.m_AttemptCount = NewManeuver.m_SuccessCount;

	// Check if this pattern is near an existing one in our spatial database
	for(auto &Existing : m_vLearnedBlockManeuvers)
	{
		if((!NewManeuver.m_aMap[0] || !Existing.m_aMap[0] || str_comp(Existing.m_aMap, NewManeuver.m_aMap) == 0) &&
			distance(Existing.m_VictimPos, NewManeuver.m_VictimPos) < 140.0f &&
			distance(Existing.m_FreezePos, NewManeuver.m_FreezePos) < 140.0f)
		{
			Existing.m_SuccessCount++;
			Existing.m_AttemptCount = std::max(Existing.m_AttemptCount + 1, Existing.m_SuccessCount);
			Existing.m_LastSeenTick = NewManeuver.m_LastSeenTick;
			Existing.m_PerchPos = mix(Existing.m_PerchPos, NewManeuver.m_PerchPos, 0.25f);
			Existing.m_FreezePos = mix(Existing.m_FreezePos, NewManeuver.m_FreezePos, 0.25f);
			if(length(NewManeuver.m_ThrowAim) > 0.1f)
				Existing.m_ThrowAim = normalize(mix(Existing.m_ThrowAim, NewManeuver.m_ThrowAim, 0.35f));
			Existing.m_ThrowVel = mix(Existing.m_ThrowVel, NewManeuver.m_ThrowVel, 0.35f);
			Existing.m_RepositionOffset = mix(Existing.m_RepositionOffset, NewManeuver.m_RepositionOffset, 0.3f);
			if(NewManeuver.m_HookHoldTicks > 0)
				Existing.m_HookHoldTicks = (Existing.m_HookHoldTicks * 2 + NewManeuver.m_HookHoldTicks) / 3;
			if(NewManeuver.m_HookReleaseDist > 5.0f)
				Existing.m_HookReleaseDist = (Existing.m_HookReleaseDist * 2.0f + NewManeuver.m_HookReleaseDist) / 3.0f;
			if(NewManeuver.m_HammerStrikeDist > 10.0f)
				Existing.m_HammerStrikeDist = mix(Existing.m_HammerStrikeDist, NewManeuver.m_HammerStrikeDist, 0.35f);
			if(NewManeuver.m_HammerDelayTicks > 0)
				Existing.m_HammerDelayTicks = (Existing.m_HammerDelayTicks + NewManeuver.m_HammerDelayTicks) / 2;
			Existing.m_VictimInitialVel = mix(Existing.m_VictimInitialVel, NewManeuver.m_VictimInitialVel, 0.35f);
			Existing.m_AttackerVel = mix(Existing.m_AttackerVel, NewManeuver.m_AttackerVel, 0.35f);

			if(NewManeuver.m_HadAnchor)
			{
				Existing.m_HadAnchor = true;
				Existing.m_AnchorPos = NewManeuver.m_AnchorPos;
			}
			if(NewManeuver.m_Jumped)
				Existing.m_Jumped = true;
			if(NewManeuver.m_Hammered)
				Existing.m_Hammered = true;

			if(g_Config.m_ClArgonBlockLearningNotify)
			{
				char aBuf[160];
				str_format(aBuf, sizeof(aBuf), "[BlockBot] Pattern refined (Q:%.1f, WinRate: %.0f%% [%d/%d], Hold:%dt) by %s!",
					Existing.QualityScore(),
					Existing.SuccessRate() * 100.0f,
					Existing.m_SuccessCount, Existing.m_AttemptCount,
					Existing.m_HookHoldTicks, pAttackerName);
				Notify(aBuf, ColorRGBA(0.4f, 1.0f, 0.5f, 1.0f));
			}
			return;
		}
	}

	PruneGarbageManeuvers();

	m_vLearnedBlockManeuvers.push_back(NewManeuver);

	if(g_Config.m_ClArgonBlockLearningNotify)
	{
		char aBuf[160];
		str_format(aBuf, sizeof(aBuf), "[BlockBot] Learned throw #%d from %s! (Chance: %.0f%%, Q:%.1f, Hold:%dt, Spd:%.1f)",
			(int)m_vLearnedBlockManeuvers.size(), pAttackerName,
			NewManeuver.SuccessRate() * 100.0f, NewManeuver.QualityScore(),
			NewManeuver.m_HookHoldTicks, length(NewManeuver.m_ThrowVel));
		Notify(aBuf, ColorRGBA(0.3f, 0.95f, 1.0f, 1.0f));

		char aChatMsg[180];
		str_format(aChatMsg, sizeof(aChatMsg), "★ Learned freeze throw #%d from %s: WinRate %.0f%%, Hold %dt, FlingSpd %.1f",
			(int)m_vLearnedBlockManeuvers.size(), pAttackerName,
			NewManeuver.SuccessRate() * 100.0f, NewManeuver.m_HookHoldTicks, length(NewManeuver.m_ThrowVel));
		GameClient()->m_Chat.AddColoredLine(aChatMsg, ColorRGBA(0.3f, 0.95f, 1.0f, 1.0f));
	}
}

void CArgon::RecordLearnedMistake(vec2 VulnerablePos, vec2 ThreatPos, vec2 FreezeLanding, const char *pKillerName, int VictimCid, int AttackerCid)
{
	if(!IsLegitimateDangerZone(VulnerablePos, ThreatPos, FreezeLanding, VictimCid, AttackerCid))
		return;

	CDangerZone Danger;
	Danger.m_VulnerablePos = VulnerablePos;
	Danger.m_ThreatPos = ThreatPos;
	Danger.m_FreezeLanding = FreezeLanding;
	Danger.m_ThreatDir = (length(ThreatPos - VulnerablePos) > 0.01f) ? normalize(ThreatPos - VulnerablePos) : vec2(1, 0);
	Danger.m_OccurrenceCount = 1;
	str_copy(Danger.m_aMap, m_aCurrentMap[0] ? m_aCurrentMap : "default");
	str_copy(Danger.m_aKillerName, pKillerName ? pKillerName : "unknown");
	Danger.m_LastDeathTick = Client()->GameTick(g_Config.m_ClDummy);

	for(auto &Existing : m_vLearnedDangerZones)
	{
		if((!Danger.m_aMap[0] || !Existing.m_aMap[0] || str_comp(Existing.m_aMap, Danger.m_aMap) == 0) &&
			distance(Existing.m_VulnerablePos, Danger.m_VulnerablePos) < 80.0f)
		{
			Existing.m_OccurrenceCount++;
			Existing.m_VulnerablePos = mix(Existing.m_VulnerablePos, Danger.m_VulnerablePos, 0.25f);
			Existing.m_ThreatPos = mix(Existing.m_ThreatPos, Danger.m_ThreatPos, 0.25f);
			Existing.m_FreezeLanding = mix(Existing.m_FreezeLanding, Danger.m_FreezeLanding, 0.25f);
			Existing.m_ThreatDir = normalize(mix(Existing.m_ThreatDir, Danger.m_ThreatDir, 0.35f));
			Existing.m_LastDeathTick = Danger.m_LastDeathTick;
			if(pKillerName && pKillerName[0])
				str_copy(Existing.m_aKillerName, pKillerName);

			if(g_Config.m_ClArgonBlockLearningNotify)
			{
				char aBuf[180];
				str_format(aBuf, sizeof(aBuf), "[BlockBot] Danger zone (x%d deaths) near (%.0f, %.0f) reinforced! Blacklisting stance!",
					Existing.m_OccurrenceCount, Existing.m_VulnerablePos.x, Existing.m_VulnerablePos.y);
				Notify(aBuf, ColorRGBA(1.0f, 0.35f, 0.35f, 1.0f));
			}
			return;
		}
	}

	if(m_vLearnedDangerZones.size() >= MAX_DANGER_ZONES)
	{
		m_vLearnedDangerZones.erase(m_vLearnedDangerZones.begin());
	}
	m_vLearnedDangerZones.push_back(Danger);

	if(g_Config.m_ClArgonBlockLearningNotify)
	{
		char aBuf[180];
		str_format(aBuf, sizeof(aBuf), "⚠ [BlockBot] Mistake analyzed! Caught at (%.0f, %.0f) by %s -> freeze. Stance blacklisted!",
			Danger.m_VulnerablePos.x, Danger.m_VulnerablePos.y, Danger.m_aKillerName);
		Notify(aBuf, ColorRGBA(1.0f, 0.25f, 0.25f, 1.0f));

		char aChatMsg[180];
		str_format(aChatMsg, sizeof(aChatMsg), "⚠ Learned from mistake: avoid position (%.0f, %.0f) vs %s",
			Danger.m_VulnerablePos.x, Danger.m_VulnerablePos.y, Danger.m_aKillerName);
		GameClient()->m_Chat.AddColoredLine(aChatMsg, ColorRGBA(1.0f, 0.4f, 0.3f, 1.0f));
	}
}

bool CArgon::IsPositionInDangerZone(vec2 Pos, float Radius, const vec2 *pThreatPos) const
{
	for(const auto &Danger : m_vLearnedDangerZones)
	{
		if(m_aCurrentMap[0] && Danger.m_aMap[0] && str_comp(m_aCurrentMap, Danger.m_aMap) != 0)
			continue;

		if(distance(Pos, Danger.m_VulnerablePos) <= Radius)
		{
			if(pThreatPos)
			{
				vec2 ThreatAngle = (length(*pThreatPos - Pos) > 0.01f) ? normalize(*pThreatPos - Pos) : vec2(1, 0);
				if(dot(ThreatAngle, Danger.m_ThreatDir) > 0.35f || distance(*pThreatPos, Danger.m_ThreatPos) < 140.0f)
					return true;
			}
			else
			{
				return true;
			}
		}
	}
	return false;
}

const CArgon::CBlockManeuver *CArgon::FindBestLearnedManeuver(vec2 VictimPos, float MaxDist) const
{
	const CBlockManeuver *pBest = nullptr;
	float BestScore = -1e9f;

	for(const auto &Maneuver : m_vLearnedBlockManeuvers)
	{
		if(m_aCurrentMap[0] && Maneuver.m_aMap[0] && str_comp(m_aCurrentMap, Maneuver.m_aMap) != 0)
			continue;

		float dVictim = distance(VictimPos, Maneuver.m_VictimPos);
		float dPerch = distance(VictimPos, Maneuver.m_PerchPos);
		float d = std::min(dVictim, dPerch);
		if(d <= MaxDist)
		{
			float WinChance = Maneuver.SuccessRate();
			float Quality = Maneuver.QualityScore();
			float Score = Quality * 2.5f + WinChance * 150.0f + (float)Maneuver.m_SuccessCount * 25.0f - d * 0.8f;

			// MISTAKE / DANGER PENALTY:
			// If this stance is a known death-trap where the bot was caught and frozen, heavily penalize it!
			if(IsPositionInDangerZone(Maneuver.m_PerchPos, 65.0f))
				Score -= 700.0f;

			if(Score > BestScore)
			{
				BestScore = Score;
				pBest = &Maneuver;
			}
		}
	}
	return pBest;
}

void CArgon::SendDummyKill()
{
	if(Client()->State() != IClient::STATE_ONLINE)
		return;

	if(!Client()->DummyConnected())
		return;

	CNetMsg_Cl_Kill Msg;
	Client()->SendPackMsg(IClient::CONN_DUMMY, &Msg, MSGFLAG_VITAL);
	Notify("Dummy auto-reset after 10s freeze!", ColorRGBA(1.0f, 0.4f, 0.4f, 1.0f));
}

void CArgon::UpdateMainTrail(const CNetObj_PlayerInput *pInput, int DummyIndex)
{
	if(!g_Config.m_ClArgonDummyParkourTrail)
		return;

	if(Client()->State() != IClient::STATE_ONLINE)
		return;

	// Only record from Main player (not dummy)
	if(DummyIndex != g_Config.m_ClDummy)
		return;

	int MainCid = GameClient()->m_Snap.m_LocalClientId;
	if(MainCid < 0 || MainCid >= MAX_CLIENTS || !GameClient()->m_Snap.m_aCharacters[MainCid].m_Active)
		return;

	const CCharacterCore &MainChar = GameClient()->m_aClients[MainCid].m_Predicted;

	// Only record safe states: alive, not frozen, not in freeze tile!
	if(MainChar.m_FreezeStart > 0 || MainChar.m_IsInFreeze || MainChar.m_DeepFrozen || IsFreezeAt(MainChar.m_Pos))
	{
		m_MainOutOfFreezeTicks = 0;
		return;
	}
	m_MainOutOfFreezeTicks++;

	// Minimal recording interval: at least 24px distance from last recorded point
	if(!m_vMainTrail.empty())
	{
		const SBreadcrumb &Last = m_vMainTrail.back();
		if(distance(MainChar.m_Pos, Last.m_Pos) < 24.0f)
			return;
	}

	SBreadcrumb Crumb;
	Crumb.m_Pos = MainChar.m_Pos;
	Crumb.m_Vel = MainChar.m_Vel;
	Crumb.m_Jump = pInput ? pInput->m_Jump : 0;
	Crumb.m_Hook = pInput ? pInput->m_Hook : 0;
	Crumb.m_HookTarget = pInput ? vec2(pInput->m_TargetX, pInput->m_TargetY) : vec2(0, 0);
	Crumb.m_Weapon = pInput ? pInput->m_WantedWeapon : 0;

	m_vMainTrail.push_back(Crumb);

	// Cap trail to 800 waypoints (~25KB, covers huge map distances with zero lag)
	if(m_vMainTrail.size() > 800)
		m_vMainTrail.erase(m_vMainTrail.begin());
}

bool CArgon::HandleDummyParkourTrail(CNetObj_PlayerInput *pDummyInput, int DummyIndex)
{
	if(!g_Config.m_ClArgonDummyParkourTrail)
		return false;

	if(Client()->State() != IClient::STATE_ONLINE || !CollisionIsValid())
		return false;

	int DummyCid = GameClient()->m_aLocalIds[DummyIndex];
	int MainCid = GameClient()->m_aLocalIds[!DummyIndex];

	if(DummyCid < 0 || DummyCid >= MAX_CLIENTS || MainCid < 0 || MainCid >= MAX_CLIENTS)
		return false;

	if(!GameClient()->m_Snap.m_aCharacters[DummyCid].m_Active || !GameClient()->m_Snap.m_aCharacters[MainCid].m_Active)
		return false;

	const CCharacterCore &DummyChar = GameClient()->m_aClients[DummyCid].m_Predicted;
	const CCharacterCore &MainChar = GameClient()->m_aClients[MainCid].m_Predicted;

	// Frozen dummy cannot parkour: check freeze timer for auto-reset
	bool DummyFrozen = (DummyChar.m_FreezeStart > 0 || DummyChar.m_IsInFreeze || DummyChar.m_DeepFrozen || IsFreezeAt(DummyChar.m_Pos));
	if(DummyFrozen)
	{
		m_DummyFrozenTicks++;
		if(g_Config.m_ClArgonDummyAutoReset && m_DummyFrozenTicks >= 500)
		{
			SendDummyKill();
			m_DummyFrozenTicks = 0;
			m_DummyParkouring = true;
			m_DummyParkourIndex = 0;
			m_DummyParkourStuckTimer = 0;
		}
		return false;
	}
	else
	{
		m_DummyFrozenTicks = 0;
	}

	float DistToMain = distance(DummyChar.m_Pos, MainChar.m_Pos);

	// If dummy is already close to Main (< 140px): parkour complete!
	if(DistToMain < 140.0f)
	{
		m_DummyParkouring = false;
		m_DummyParkourIndex = 0;
		m_DummyParkourStuckTimer = 0;
		return false;
	}

	// Auto-activate parkouring if far from main (> 400px), or if main is safe out of freeze for 30s+ (1500 ticks) and dummy is separated (> 180px)
	if(!m_DummyParkouring)
	{
		if(DistToMain > 400.0f)
		{
			m_DummyParkouring = true;
		}
		else if(g_Config.m_ClArgonDummyReturnAfter30s && m_MainOutOfFreezeTicks >= 1500 && DistToMain > 180.0f)
		{
			m_DummyParkouring = true;
		}
	}

	if(!m_DummyParkouring || m_vMainTrail.empty())
		return false;

	// Find the closest waypoint to dummy
	int ClosestIdx = -1;
	float ClosestDist = 1e9f;
	for(int i = 0; i < (int)m_vMainTrail.size(); ++i)
	{
		float d = distance(DummyChar.m_Pos, m_vMainTrail[i].m_Pos);
		if(d < ClosestDist)
		{
			ClosestDist = d;
			ClosestIdx = i;
		}
	}

	if(ClosestIdx < 0)
		return false;

	// Advance to the next waypoint along the trail towards Main
	int TargetIdx = ClosestIdx;
	if(ClosestDist < 32.0f && TargetIdx + 1 < (int)m_vMainTrail.size())
		TargetIdx++;

	// Look ahead a couple waypoints if reachable in direct line of sight without freeze
	if(TargetIdx + 1 < (int)m_vMainTrail.size())
	{
		vec2 NextPos = m_vMainTrail[TargetIdx + 1].m_Pos;
		if(Collision()->IntersectLine(DummyChar.m_Pos, NextPos, nullptr, nullptr) == 0 && !CheckFreezePath(DummyChar.m_Pos, NextPos))
			TargetIdx++;
	}

	m_DummyParkourIndex = TargetIdx;
	const SBreadcrumb &TargetWp = m_vMainTrail[TargetIdx];
	vec2 Delta = TargetWp.m_Pos - DummyChar.m_Pos;

	// Horizontal movement
	if(Delta.x > 8.0f)
		pDummyInput->m_Direction = 1;
	else if(Delta.x < -8.0f)
		pDummyInput->m_Direction = -1;
	else
		pDummyInput->m_Direction = 0;

	// Jump logic: jump if waypoint requires height, or main jumped, or obstacle in front
	bool ObstacleInFront = Collision()->CheckPoint(round_to_int(DummyChar.m_Pos.x + pDummyInput->m_Direction * 20.0f), round_to_int(DummyChar.m_Pos.y));
	bool NeedsJump = (Delta.y < -16.0f) || TargetWp.m_Jump || ObstacleInFront;

	static int s_ParkourJumpRelease = 0;
	if(NeedsJump)
	{
		s_ParkourJumpRelease = (s_ParkourJumpRelease + 1) % 4;
		pDummyInput->m_Jump = (s_ParkourJumpRelease != 0) ? 1 : 0;
	}
	else
	{
		pDummyInput->m_Jump = 0;
		s_ParkourJumpRelease = 0;
	}

	// Hook logic: mimic recorded hook or hook upwards towards ceiling/walls to climb
	if(TargetWp.m_Hook)
	{
		pDummyInput->m_TargetX = round_to_int(TargetWp.m_HookTarget.x);
		pDummyInput->m_TargetY = round_to_int(TargetWp.m_HookTarget.y);
		pDummyInput->m_Hook = 1;
	}
	else if(Delta.y < -40.0f)
	{
		vec2 CeilingTile, CeilingHit;
		if(Collision()->IntersectLine(DummyChar.m_Pos, DummyChar.m_Pos + vec2(0.0f, -340.0f), &CeilingTile, &CeilingHit))
		{
			pDummyInput->m_TargetX = 0;
			pDummyInput->m_TargetY = -200;
			pDummyInput->m_Hook = 1;
		}
		else
		{
			pDummyInput->m_Hook = 0;
		}
	}
	else
	{
		pDummyInput->m_Hook = 0;
	}

	// Stuck detection: if barely moving, try emergency jump or skip to next waypoint
	if(length(DummyChar.m_Vel) < 0.2f)
	{
		m_DummyParkourStuckTimer++;
		if(m_DummyParkourStuckTimer > 50)
		{
			pDummyInput->m_Jump = 1;
			if(m_DummyParkourStuckTimer > 100 && TargetIdx + 1 < (int)m_vMainTrail.size())
			{
				m_DummyParkourIndex = TargetIdx + 1;
				m_DummyParkourStuckTimer = 0;
			}
		}
	}
	else
	{
		m_DummyParkourStuckTimer = 0;
	}

	ApplyAvoidFreeze(DummyChar, pDummyInput, false);
	return true;
}

void CArgon::RenderTeeGlow(vec2 BodyPos, int ClientId, float Alpha)
{
	if(!g_Config.m_ClArgonTeeGlow)
		return;

	int LocalMain = GameClient()->m_aLocalIds[0];
	int LocalDummy = GameClient()->m_aLocalIds[1];
	bool IsSelf = (ClientId == -2 || ClientId == LocalMain || (LocalDummy >= 0 && ClientId == LocalDummy));
	bool IsFriend = (ClientId >= 0 && ClientId < MAX_CLIENTS && GameClient()->m_aClients[ClientId].m_Friend);

	if(!IsSelf && (!g_Config.m_ClArgonTeeGlowFriends || !IsFriend))
		return;

	ColorRGBA GlowColor;
	if(g_Config.m_ClArgonTeeGlowRainbow)
	{
		float Hue = std::fmod((float)Client()->GlobalTime() * 0.35f, 1.0f);
		GlowColor = color_cast<ColorRGBA>(ColorHSLA(Hue, 0.95f, 0.60f, 1.0f));
	}
	else
	{
		GlowColor = color_cast<ColorRGBA>(ColorHSLA(g_Config.m_ClArgonTeeGlowColor));
	}

	const float OuterRadius = (float)std::clamp(g_Config.m_ClArgonTeeGlowRadius, 10, 80);
	const float InnerRadius = 16.0f;
	const int Segments = 24;
	const float AngleStep = (2.0f * pi) / (float)Segments;

	Graphics()->TextureClear();
	Graphics()->QuadsBegin();

	ColorRGBA InnerColor(GlowColor.r, GlowColor.g, GlowColor.b, GlowColor.a * 0.45f * Alpha);
	ColorRGBA OuterColor(GlowColor.r, GlowColor.g, GlowColor.b, 0.0f);

	for(int i = 0; i < Segments; ++i)
	{
		float a1 = (float)i * AngleStep;
		float a2 = (float)(i + 1) * AngleStep;
		vec2 d1(std::cos(a1), std::sin(a1));
		vec2 d2(std::cos(a2), std::sin(a2));

		vec2 in1 = BodyPos + d1 * InnerRadius;
		vec2 in2 = BodyPos + d2 * InnerRadius;
		vec2 out1 = BodyPos + d1 * OuterRadius;
		vec2 out2 = BodyPos + d2 * OuterRadius;

		Graphics()->SetColor4(InnerColor, InnerColor, OuterColor, OuterColor);
		IGraphics::CFreeformItem Quad(in1, in2, out2, out1);
		Graphics()->QuadsDrawFreeform(&Quad, 1);
	}

	ColorRGBA CoreColor(GlowColor.r, GlowColor.g, GlowColor.b, GlowColor.a * 0.30f * Alpha);
	Graphics()->SetColor(CoreColor);
	for(int i = 0; i < Segments; ++i)
	{
		float a1 = (float)i * AngleStep;
		float a2 = (float)(i + 1) * AngleStep;
		vec2 d1(std::cos(a1), std::sin(a1));
		vec2 d2(std::cos(a2), std::sin(a2));
		vec2 in1 = BodyPos + d1 * InnerRadius;
		vec2 in2 = BodyPos + d2 * InnerRadius;
		IGraphics::CFreeformItem CenterTri(BodyPos, BodyPos, in2, in1);
		Graphics()->QuadsDrawFreeform(&CenterTri, 1);
	}

	Graphics()->QuadsEnd();
}

void CArgon::RenderTeeWings(vec2 BodyPos, vec2 Dir, int ClientId, float Alpha)
{
	if(!g_Config.m_ClArgonAccessories || !g_Config.m_ClArgonAccessoriesWings)
		return;

	int LocalMain = GameClient()->m_aLocalIds[0];
	int LocalDummy = GameClient()->m_aLocalIds[1];
	bool IsSelf = (ClientId == -2 || ClientId == LocalMain || (LocalDummy >= 0 && ClientId == LocalDummy));
	bool IsFriend = (ClientId >= 0 && ClientId < MAX_CLIENTS && GameClient()->m_aClients[ClientId].m_Friend);

	if(!IsSelf && (!g_Config.m_ClArgonAccessoriesFriends || !IsFriend))
		return;

	ColorRGBA WingCol = color_cast<ColorRGBA>(ColorHSLA(g_Config.m_ClArgonAccessoriesWingsColor));
	WingCol.a *= Alpha;

	float Time = (float)Client()->GlobalTime();
	float Flap = std::sin(Time * 7.5f) * 0.28f;

	Graphics()->TextureClear();
	Graphics()->QuadsBegin();

	for(int Side = -1; Side <= 1; Side += 2)
	{
		vec2 Root = BodyPos + vec2((float)Side * 10.0f, -4.0f);
		float BaseAngle = (Side < 0) ? (pi * 0.85f - Flap) : (pi * 0.15f + Flap);

		for(int f = 0; f < 3; ++f)
		{
			float FeatherAngle = BaseAngle + (float)Side * ((float)f * 0.22f - 0.15f);
			float Len = 28.0f - (float)f * 4.0f;
			float Spread = 9.0f;

			vec2 Tip = Root + vec2(std::cos(FeatherAngle), -std::sin(FeatherAngle)) * Len;
			vec2 Norm((float)Side * -std::sin(FeatherAngle), (float)Side * std::cos(FeatherAngle));

			vec2 Edge1 = Root + Norm * Spread * 0.5f;
			vec2 Edge2 = Root - Norm * Spread * 0.5f;
			vec2 MidTip = Tip - vec2(std::cos(FeatherAngle), -std::sin(FeatherAngle)) * 4.0f + Norm * (float)Side * 2.0f;

			ColorRGBA TipColor(WingCol.r, WingCol.g, WingCol.b, WingCol.a * 0.95f);
			ColorRGBA BaseColor(WingCol.r * 0.75f, WingCol.g * 0.75f, WingCol.b * 0.75f, WingCol.a * 0.85f);

			Graphics()->SetColor4(BaseColor, BaseColor, TipColor, TipColor);
			IGraphics::CFreeformItem WingQuad(Edge1, Edge2, Tip, MidTip);
			Graphics()->QuadsDrawFreeform(&WingQuad, 1);
		}
	}

	Graphics()->QuadsEnd();
}

void CArgon::RenderTeeLaserWings(vec2 BodyPos, vec2 Dir, int ClientId, float Alpha, float Scale)
{
	if(!g_Config.m_ClArgonAccessories || !g_Config.m_ClArgonAccessoriesLaserWings)
		return;

	int LocalMain = GameClient()->m_aLocalIds[0];
	int LocalDummy = GameClient()->m_aLocalIds[1];
	bool IsSelf = (ClientId == -2 || ClientId == LocalMain || (LocalDummy >= 0 && ClientId == LocalDummy));
	bool IsFriend = (ClientId >= 0 && ClientId < MAX_CLIENTS && GameClient()->m_aClients[ClientId].m_Friend);

	if(!IsSelf && (!g_Config.m_ClArgonAccessoriesFriends || !IsFriend))
		return;

	ColorRGBA OuterCol = color_cast<ColorRGBA>(ColorHSLA(g_Config.m_ClArgonAccessoriesLaserWingsColor));
	OuterCol.a *= Alpha;
	ColorRGBA InnerCol = ColorRGBA(
		std::min(1.0f, OuterCol.r * 0.35f + 0.65f),
		std::min(1.0f, OuterCol.g * 0.35f + 0.65f),
		std::min(1.0f, OuterCol.b * 0.35f + 0.65f),
		OuterCol.a * 0.95f);

	float FacingX = 1.0f;
	if(std::abs(Dir.x) > 0.05f)
		FacingX = (Dir.x > 0.0f) ? 1.0f : -1.0f;

	vec2 LookNorm = (length(Dir) > 0.001f) ? normalize(Dir) : vec2(FacingX, 0.0f);
	// Mounted on the BACK (spine) of the Tee, opposite to facing direction
	vec2 SpineBase = BodyPos - vec2(FacingX * 13.0f * Scale, (LookNorm.y * 5.0f + 2.0f) * Scale);

	float Time = (float)Client()->GlobalTime();
	float Flap = std::sin(Time * 6.5f) * 0.22f + std::sin(Time * 13.0f) * 0.06f;
	float Pulse = 1.0f + 0.12f * std::sin(Time * 15.0f);

	int Beams = std::clamp(g_Config.m_ClArgonAccessoriesLaserWingsBeams, 2, 6);

	auto DrawLaserQuad = [this](vec2 From, vec2 To, ColorRGBA Col, float Width) {
		float Len = distance(From, To);
		if(Len <= 0.001f)
			return;
		vec2 SegmentDir = (To - From) / Len;
		vec2 Out = vec2(SegmentDir.y, -SegmentDir.x) * Width;
		Graphics()->SetColor(Col);
		IGraphics::CFreeformItem Quad(From - Out, From + Out, To - Out, To + Out);
		Graphics()->QuadsDrawFreeform(&Quad, 1);
	};

	Graphics()->TextureClear();
	Graphics()->QuadsBegin();

	// 1. Sleek Cyber Spine Mount Hub on Tee's back
	{
		ColorRGBA HubDark(0.12f, 0.14f, 0.18f, 0.95f * Alpha);
		vec2 HubTop = SpineBase + vec2(0.0f, -7.0f * Scale);
		vec2 HubBottom = SpineBase + vec2(0.0f, 7.0f * Scale);
		vec2 HubBack = SpineBase - vec2(FacingX * 6.0f * Scale, 0.0f);
		vec2 HubFront = SpineBase + vec2(FacingX * 3.0f * Scale, 0.0f);

		Graphics()->SetColor(HubDark);
		IGraphics::CFreeformItem HubQuad(HubTop, HubFront, HubBottom, HubBack);
		Graphics()->QuadsDrawFreeform(&HubQuad, 1);

		// Glowing Cyber Power Reactor in the center of the mount
		Graphics()->SetColor(OuterCol);
		vec2 CoreTop = SpineBase + vec2(0.0f, -3.5f * Scale);
		vec2 CoreBottom = SpineBase + vec2(0.0f, 3.5f * Scale);
		vec2 CoreBack = SpineBase - vec2(FacingX * 3.5f * Scale, 0.0f);
		vec2 CoreFront = SpineBase + vec2(FacingX * 1.5f * Scale, 0.0f);
		IGraphics::CFreeformItem CoreQuad(CoreTop, CoreFront, CoreBottom, CoreBack);
		Graphics()->QuadsDrawFreeform(&CoreQuad, 1);

		Graphics()->SetColor(InnerCol);
		IGraphics::CQuadItem CorePoint(SpineBase.x - 1.5f * Scale, SpineBase.y - 1.5f * Scale, 3.0f * Scale, 3.0f * Scale);
		Graphics()->QuadsDrawTL(&CorePoint, 1);
	}

	// 2. Render Far Wing then Near Wing with perspective depth sorting
	for(int WingPass = 0; WingPass < 2; ++WingPass)
	{
		float WingScale = (WingPass == 0) ? (0.86f * Scale) : (1.0f * Scale);
		float DepthAlpha = (WingPass == 0) ? 0.70f : 1.0f;
		vec2 WingRoot = SpineBase + ((WingPass == 0) ? vec2(FacingX * 3.0f * Scale, -3.0f * Scale) : vec2(-FacingX * 2.0f * Scale, 0.0f));

		ColorRGBA WingOuter = ColorRGBA(OuterCol.r, OuterCol.g, OuterCol.b, OuterCol.a * DepthAlpha);
		ColorRGBA WingInner = ColorRGBA(InnerCol.r, InnerCol.g, InnerCol.b, InnerCol.a * DepthAlpha);

		// Backward sweeping angle: facing opposite to FacingX
		float SweepBase = (FacingX > 0.0f) ? (pi - 0.16f) : (0.16f);
		float FlapMod = (WingPass == 0) ? -Flap : Flap;

		vec2 aRoots[6];
		vec2 aJoints[6];
		vec2 aTips[6];

		for(int b = 0; b < Beams; ++b)
		{
			float SpreadProgress = (float)b / (float)(Beams > 1 ? (Beams - 1) : 1);
			float AngleOffset = (FacingX > 0.0f) ? (-SpreadProgress * 0.72f - FlapMod) : (SpreadProgress * 0.72f + FlapMod);
			float BeamAngle = SweepBase + AngleOffset;

			float RibLen = (18.0f - SpreadProgress * 3.5f) * Pulse * WingScale;
			float BladeLen = (32.0f - SpreadProgress * 7.0f) * Pulse * WingScale;

			aRoots[b] = WingRoot + vec2(0.0f, (float)b * 2.2f * Scale);
			vec2 JointDir(std::cos(BeamAngle), -std::sin(BeamAngle));
			aJoints[b] = aRoots[b] + JointDir * RibLen;

			float TipAngle = BeamAngle + ((FacingX > 0.0f) ? -0.28f : 0.28f);
			vec2 TipDir(std::cos(TipAngle), -std::sin(TipAngle));
			aTips[b] = aJoints[b] + TipDir * BladeLen;
		}

		// A. Wide glowing plasma aura (outer soft bloom)
		ColorRGBA AuraCol(WingOuter.r, WingOuter.g, WingOuter.b, WingOuter.a * 0.32f);
		for(int b = 0; b < Beams; ++b)
		{
			DrawLaserQuad(aRoots[b], aJoints[b], AuraCol, 6.5f * WingScale);
			DrawLaserQuad(aJoints[b], aTips[b], AuraCol, 5.0f * WingScale);
		}

		// B. Connecting plasma lattice / web between adjacent blades
		for(int b = 1; b < Beams; ++b)
		{
			ColorRGBA WebCol(WingOuter.r, WingOuter.g, WingOuter.b, WingOuter.a * 0.50f);
			DrawLaserQuad(aJoints[b - 1], aJoints[b], WebCol, 2.8f * WingScale);
			DrawLaserQuad(aTips[b - 1], aTips[b], WebCol, 2.2f * WingScale);
		}

		// C. Primary neon laser blades
		for(int b = 0; b < Beams; ++b)
		{
			DrawLaserQuad(aRoots[b], aJoints[b], WingOuter, 4.0f * WingScale);
			DrawLaserQuad(aJoints[b], aTips[b], WingOuter, 3.2f * WingScale);
		}

		// D. Concentrated white-hot energy core
		for(int b = 0; b < Beams; ++b)
		{
			DrawLaserQuad(aRoots[b], aJoints[b], WingInner, 1.8f * WingScale);
			DrawLaserQuad(aJoints[b], aTips[b], WingInner, 1.4f * WingScale);
		}

		// E. Glowing energetic joint emitter nodes
		for(int b = 0; b < Beams; ++b)
		{
			Graphics()->SetColor(WingOuter);
			Graphics()->DrawCircle(aJoints[b].x, aJoints[b].y, 4.2f * WingScale, 10);
			Graphics()->DrawCircle(aTips[b].x, aTips[b].y, 3.2f * WingScale, 10);
			Graphics()->SetColor(WingInner);
			Graphics()->DrawCircle(aJoints[b].x, aJoints[b].y, 2.0f * WingScale, 10);
			Graphics()->DrawCircle(aTips[b].x, aTips[b].y, 1.6f * WingScale, 10);
		}
	}

	Graphics()->QuadsEnd();
}

void CArgon::RenderTeeHalo(vec2 BodyPos, vec2 Dir, int ClientId, float Alpha, float Scale)
{
	if(!g_Config.m_ClArgonAccessories || !g_Config.m_ClArgonAccessoriesHalo)
		return;

	int LocalMain = GameClient()->m_aLocalIds[0];
	int LocalDummy = GameClient()->m_aLocalIds[1];
	bool IsSelf = (ClientId == -2 || ClientId == LocalMain || (LocalDummy >= 0 && ClientId == LocalDummy));
	bool IsFriend = (ClientId >= 0 && ClientId < MAX_CLIENTS && GameClient()->m_aClients[ClientId].m_Friend);

	if(!IsSelf && (!g_Config.m_ClArgonAccessoriesFriends || !IsFriend))
		return;

	ColorRGBA HaloCol = color_cast<ColorRGBA>(ColorHSLA(g_Config.m_ClArgonAccessoriesHaloColor));
	HaloCol.a *= Alpha;
	ColorRGBA InnerCore = ColorRGBA(
		std::min(1.0f, HaloCol.r * 0.35f + 0.65f),
		std::min(1.0f, HaloCol.g * 0.35f + 0.65f),
		std::min(1.0f, HaloCol.b * 0.35f + 0.65f),
		HaloCol.a * 0.95f);

	float Time = (float)Client()->GlobalTime();
	float Bob = std::sin(Time * 4.0f) * 2.0f;
	float TiltX = std::clamp(Dir.x, -1.0f, 1.0f) * 3.5f;

	vec2 HaloCenter = BodyPos + vec2(TiltX, (-32.0f + Bob) * Scale);
	float RadiusX = 17.0f * Scale;
	float RadiusY = 5.5f * Scale;

	Graphics()->TextureClear();
	Graphics()->QuadsBegin();

	const int Segments = 24;
	for(int i = 0; i < Segments; ++i)
	{
		float a1 = 2.0f * pi * ((float)i / (float)Segments);
		float a2 = 2.0f * pi * ((float)(i + 1) / (float)Segments);

		vec2 p1 = HaloCenter + vec2(std::cos(a1) * RadiusX, std::sin(a1) * RadiusY);
		vec2 p2 = HaloCenter + vec2(std::cos(a2) * RadiusX, std::sin(a2) * RadiusY);

		vec2 SegmentDir = normalize(p2 - p1);
		vec2 Out = vec2(SegmentDir.y, -SegmentDir.x) * (2.8f * Scale);
		vec2 In = vec2(SegmentDir.y, -SegmentDir.x) * (1.2f * Scale);

		// Outer glow
		Graphics()->SetColor(HaloCol);
		IGraphics::CFreeformItem OuterQuad(p1 - Out, p1 + Out, p2 - Out, p2 + Out);
		Graphics()->QuadsDrawFreeform(&OuterQuad, 1);

		// Inner bright core
		Graphics()->SetColor(InnerCore);
		IGraphics::CFreeformItem InnerQuad(p1 - In, p1 + In, p2 - In, p2 + In);
		Graphics()->QuadsDrawFreeform(&InnerQuad, 1);
	}

	Graphics()->QuadsEnd();
}

void CArgon::RenderTeeChinaHat(vec2 BodyPos, vec2 Dir, int ClientId, float Alpha, float Scale)
{
	if(!g_Config.m_ClArgonAccessories || !g_Config.m_ClArgonAccessoriesChinaHat)
		return;

	int LocalMain = GameClient()->m_aLocalIds[0];
	int LocalDummy = GameClient()->m_aLocalIds[1];
	bool IsSelf = (ClientId == -2 || ClientId == LocalMain || (LocalDummy >= 0 && ClientId == LocalDummy));
	bool IsFriend = (ClientId >= 0 && ClientId < MAX_CLIENTS && GameClient()->m_aClients[ClientId].m_Friend);

	if(!IsSelf && (!g_Config.m_ClArgonAccessoriesFriends || !IsFriend))
		return;

	ColorRGBA HatCol = color_cast<ColorRGBA>(ColorHSLA(g_Config.m_ClArgonAccessoriesHatColor));
	HatCol.a *= Alpha;

	float TiltX = std::clamp(Dir.x, -1.0f, 1.0f) * 4.0f;
	vec2 Peak = BodyPos + vec2(TiltX, -30.0f * Scale);
	vec2 RimL = BodyPos + vec2(-24.0f * Scale, -15.0f * Scale);
	vec2 RimR = BodyPos + vec2(24.0f * Scale, -15.0f * Scale);
	vec2 RimCenter = BodyPos + vec2(TiltX * 0.5f, -12.0f * Scale);

	Graphics()->TextureClear();
	Graphics()->QuadsBegin();

	ColorRGBA ShadeL(HatCol.r * 0.82f, HatCol.g * 0.82f, HatCol.b * 0.82f, HatCol.a * 0.95f);
	Graphics()->SetColor(ShadeL);
	IGraphics::CFreeformItem LeftSlope(RimL, RimCenter, Peak, Peak);
	Graphics()->QuadsDrawFreeform(&LeftSlope, 1);

	ColorRGBA ShadeR(HatCol.r * 1.0f, HatCol.g * 1.0f, HatCol.b * 1.0f, HatCol.a * 0.95f);
	Graphics()->SetColor(ShadeR);
	IGraphics::CFreeformItem RightSlope(RimCenter, RimR, Peak, Peak);
	Graphics()->QuadsDrawFreeform(&RightSlope, 1);

	ColorRGBA RimShadow(HatCol.r * 0.40f, HatCol.g * 0.40f, HatCol.b * 0.40f, HatCol.a * 0.90f);
	Graphics()->SetColor(RimShadow);
	vec2 BottomArch = RimCenter + vec2(0.0f, 3.5f * Scale);
	IGraphics::CFreeformItem UndersideL(RimL, RimCenter, BottomArch, RimL);
	IGraphics::CFreeformItem UndersideR(RimCenter, RimR, RimR, BottomArch);
	Graphics()->QuadsDrawFreeform(&UndersideL, 1);
	Graphics()->QuadsDrawFreeform(&UndersideR, 1);

	ColorRGBA RibbonCol(1.0f, 0.25f, 0.25f, HatCol.a * 0.90f);
	Graphics()->SetColor(RibbonCol);
	vec2 BandL = RimL + vec2(1.5f * Scale, -2.5f * Scale);
	vec2 BandR = RimR + vec2(-1.5f * Scale, -2.5f * Scale);
	vec2 BandMid = RimCenter + vec2(0.0f, -2.5f * Scale);
	IGraphics::CFreeformItem BandLeft(RimL, RimCenter, BandMid, BandL);
	IGraphics::CFreeformItem BandRight(RimCenter, RimR, BandR, BandMid);
	Graphics()->QuadsDrawFreeform(&BandLeft, 1);
	Graphics()->QuadsDrawFreeform(&BandRight, 1);

	ColorRGBA TopKnot(1.0f, 0.85f, 0.2f, HatCol.a);
	Graphics()->SetColor(TopKnot);
	IGraphics::CQuadItem Finial(Peak.x - 2.5f * Scale, Peak.y - 2.5f * Scale, 5.0f * Scale, 5.0f * Scale);
	Graphics()->QuadsDrawTL(&Finial, 1);

	Graphics()->QuadsEnd();
}

void CArgon::RenderTeeKatana(vec2 BodyPos, vec2 Dir, int ClientId, float Alpha, float Scale)
{
	if(!g_Config.m_ClArgonAccessories || !g_Config.m_ClArgonAccessoriesKatana)
		return;

	int LocalMain = GameClient()->m_aLocalIds[0];
	int LocalDummy = GameClient()->m_aLocalIds[1];
	bool IsSelf = (ClientId == -2 || ClientId == LocalMain || (LocalDummy >= 0 && ClientId == LocalDummy));
	bool IsFriend = (ClientId >= 0 && ClientId < MAX_CLIENTS && GameClient()->m_aClients[ClientId].m_Friend);

	if(!IsSelf && (!g_Config.m_ClArgonAccessoriesFriends || !IsFriend))
		return;

	ColorRGBA KatanaAccent = color_cast<ColorRGBA>(ColorHSLA(g_Config.m_ClArgonAccessoriesKatanaColor));
	KatanaAccent.a *= Alpha;

	float FacingX = 1.0f;
	if(std::abs(Dir.x) > 0.05f)
		FacingX = (Dir.x > 0.0f) ? 1.0f : -1.0f;

	// Strapped diagonally across the back
	vec2 MountPos = BodyPos - vec2(FacingX * 6.0f * Scale, 2.0f * Scale);
	float KatanaAngle = (FacingX > 0.0f) ? (-pi * 0.28f) : (pi * 0.28f);
	vec2 Axis(std::cos(KatanaAngle), std::sin(KatanaAngle));
	vec2 Normal(-Axis.y, Axis.x);

	Graphics()->TextureClear();
	Graphics()->QuadsBegin();

	auto DrawSegment = [this](vec2 P1, vec2 P2, float W1, float W2, ColorRGBA Col) {
		float Len = distance(P1, P2);
		if(Len <= 0.001f)
			return;
		vec2 D = (P2 - P1) / Len;
		vec2 N(-D.y, D.x);
		Graphics()->SetColor(Col);
		IGraphics::CFreeformItem Quad(P1 - N * W1, P1 + N * W1, P2 + N * W2, P2 - N * W2);
		Graphics()->QuadsDrawFreeform(&Quad, 1);
	};

	// 1. Saya (Scabbard)
	vec2 SheathStart = MountPos - Axis * (4.0f * Scale);
	vec2 SheathEnd = MountPos - Axis * (28.0f * Scale);
	ColorRGBA SheathCol(0.12f, 0.12f, 0.15f, 0.95f * Alpha);
	DrawSegment(SheathStart, SheathEnd, 2.8f * Scale, 2.2f * Scale, SheathCol);

	// Sheath neon accent line
	ColorRGBA SheathAccent(KatanaAccent.r, KatanaAccent.g, KatanaAccent.b, KatanaAccent.a * 0.85f);
	DrawSegment(SheathStart - Axis * (2.0f * Scale), SheathEnd + Axis * (2.0f * Scale), 0.9f * Scale, 0.7f * Scale, SheathAccent);

	// Kojiri (sheath gold cap)
	ColorRGBA GoldCap(0.95f, 0.82f, 0.35f, 0.95f * Alpha);
	DrawSegment(SheathEnd, SheathEnd - Axis * (3.0f * Scale), 2.2f * Scale, 0.8f * Scale, GoldCap);

	// 2. Tsuba (Golden Guard)
	vec2 TsubaPos = SheathStart;
	vec2 TsubaL = TsubaPos - Normal * (5.5f * Scale);
	vec2 TsubaR = TsubaPos + Normal * (5.5f * Scale);
	DrawSegment(TsubaL, TsubaR, 1.4f * Scale, 1.4f * Scale, GoldCap);

	// 3. Tsuka (Hilt)
	vec2 HiltEnd = TsubaPos + Axis * (16.0f * Scale);
	ColorRGBA HiltWrap(0.18f, 0.20f, 0.24f, 0.95f * Alpha);
	DrawSegment(TsubaPos, HiltEnd, 2.4f * Scale, 2.2f * Scale, HiltWrap);

	// Diamond pattern bindings
	for(int i = 0; i < 3; ++i)
	{
		vec2 KnotPos = TsubaPos + Axis * ((3.5f + (float)i * 4.0f) * Scale);
		DrawSegment(KnotPos - Normal * (2.0f * Scale), KnotPos + Normal * (2.0f * Scale), 0.8f * Scale, 0.8f * Scale, SheathAccent);
	}

	// Kashira (Pommel Cap)
	DrawSegment(HiltEnd, HiltEnd + Axis * (2.2f * Scale), 2.3f * Scale, 1.8f * Scale, GoldCap);

	// 4. Hanging physics tassel / ribbon
	float Time = (float)Client()->GlobalTime();
	float Sway = std::sin(Time * 5.0f) * (3.5f * Scale);
	vec2 TasselP1 = HiltEnd + Axis * (2.0f * Scale);
	vec2 TasselP2 = TasselP1 + vec2(Sway * 0.5f, 7.0f * Scale);
	vec2 TasselP3 = TasselP2 + vec2(Sway, 8.0f * Scale);
	DrawSegment(TasselP1, TasselP2, 1.2f * Scale, 1.0f * Scale, KatanaAccent);
	DrawSegment(TasselP2, TasselP3, 1.0f * Scale, 0.5f * Scale, KatanaAccent);

	Graphics()->QuadsEnd();
}

void CArgon::RenderTeeHorns(vec2 BodyPos, vec2 Dir, int ClientId, float Alpha, float Scale)
{
	if(!g_Config.m_ClArgonAccessories || !g_Config.m_ClArgonAccessoriesHorns)
		return;

	int LocalMain = GameClient()->m_aLocalIds[0];
	int LocalDummy = GameClient()->m_aLocalIds[1];
	bool IsSelf = (ClientId == -2 || ClientId == LocalMain || (LocalDummy >= 0 && ClientId == LocalDummy));
	bool IsFriend = (ClientId >= 0 && ClientId < MAX_CLIENTS && GameClient()->m_aClients[ClientId].m_Friend);

	if(!IsSelf && (!g_Config.m_ClArgonAccessoriesFriends || !IsFriend))
		return;

	ColorRGBA HornsCol = color_cast<ColorRGBA>(ColorHSLA(g_Config.m_ClArgonAccessoriesHornsColor));
	HornsCol.a *= Alpha;
	ColorRGBA HornsGlow(
		std::min(1.0f, HornsCol.r * 0.4f + 0.6f),
		std::min(1.0f, HornsCol.g * 0.4f + 0.6f),
		std::min(1.0f, HornsCol.b * 0.4f + 0.6f),
		HornsCol.a);

	float TiltX = std::clamp(Dir.x, -1.0f, 1.0f) * (3.0f * Scale);
	float Time = (float)Client()->GlobalTime();
	float Pulse = 1.0f + 0.15f * std::sin(Time * 8.0f);

	Graphics()->TextureClear();
	Graphics()->QuadsBegin();

	auto DrawQuad = [this](vec2 P1, vec2 P2, vec2 P3, vec2 P4, ColorRGBA Col1, ColorRGBA Col2) {
		Graphics()->SetColor4(Col1, Col1, Col2, Col2);
		IGraphics::CFreeformItem Quad(P1, P2, P3, P4);
		Graphics()->QuadsDrawFreeform(&Quad, 1);
	};

	for(int Side = -1; Side <= 1; Side += 2)
	{
		vec2 Root = BodyPos + vec2(((float)Side * 13.0f + TiltX) * Scale, -16.0f * Scale);

		vec2 p0 = Root;
		vec2 p1 = p0 + vec2((float)Side * 4.0f * Scale, -8.0f * Scale);
		vec2 p2 = p1 + vec2((float)Side * 8.0f * Scale, -9.0f * Scale);
		vec2 p3 = p2 + vec2((float)Side * 6.0f * Scale, -4.0f * Scale * Pulse);

		ColorRGBA DarkBase(0.12f, 0.12f, 0.14f, 0.95f * Alpha);
		ColorRGBA MidCol(HornsCol.r * 0.6f, HornsCol.g * 0.6f, HornsCol.b * 0.6f, HornsCol.a * 0.95f);
		ColorRGBA TipCol(HornsGlow.r, HornsGlow.g, HornsGlow.b, HornsGlow.a);

		vec2 n0 = vec2(0.0f, 1.0f) * (4.2f * Scale);
		vec2 n1 = vec2(-0.4f * (float)Side, 0.9f) * (3.5f * Scale);
		DrawQuad(p0 - n0, p0 + n0, p1 + n1, p1 - n1, DarkBase, MidCol);

		vec2 n2 = vec2(-0.8f * (float)Side, 0.6f) * (2.4f * Scale);
		DrawQuad(p1 - n1, p1 + n1, p2 + n2, p2 - n2, MidCol, HornsCol);
		DrawQuad(p2 - n2, p2 + n2, p3, p3, HornsCol, TipCol);

		Graphics()->SetColor(HornsGlow);
		vec2 RingL = p1 - n1 * 1.15f;
		vec2 RingR = p1 + n1 * 1.15f;
		IGraphics::CFreeformItem Ring(RingL, RingR, RingR + vec2(0, 1.2f * Scale), RingL + vec2(0, 1.2f * Scale));
		Graphics()->QuadsDrawFreeform(&Ring, 1);

		Graphics()->SetColor(TipCol);
		Graphics()->DrawCircle(p3.x, p3.y, 2.5f * Scale * Pulse, 8);
	}

	Graphics()->QuadsEnd();
}

void CArgon::RenderTeeCrown(vec2 BodyPos, vec2 Dir, int ClientId, float Alpha, float Scale)
{
	if(!g_Config.m_ClArgonAccessories || !g_Config.m_ClArgonAccessoriesCrown)
		return;

	int LocalMain = GameClient()->m_aLocalIds[0];
	int LocalDummy = GameClient()->m_aLocalIds[1];
	bool IsSelf = (ClientId == -2 || ClientId == LocalMain || (LocalDummy >= 0 && ClientId == LocalDummy));
	bool IsFriend = (ClientId >= 0 && ClientId < MAX_CLIENTS && GameClient()->m_aClients[ClientId].m_Friend);

	if(!IsSelf && (!g_Config.m_ClArgonAccessoriesFriends || !IsFriend))
		return;

	ColorRGBA JewelCol = color_cast<ColorRGBA>(ColorHSLA(g_Config.m_ClArgonAccessoriesCrownColor));
	JewelCol.a *= Alpha;

	float TiltX = std::clamp(Dir.x, -1.0f, 1.0f) * (3.5f * Scale);
	vec2 CrownBase = BodyPos + vec2(TiltX, -23.0f * Scale);

	Graphics()->TextureClear();
	Graphics()->QuadsBegin();

	ColorRGBA GoldBase(0.96f, 0.78f, 0.22f, 0.95f * Alpha);
	ColorRGBA GoldShadow(0.78f, 0.60f, 0.12f, 0.95f * Alpha);
	ColorRGBA GoldHighlight(1.0f, 0.92f, 0.45f, 0.95f * Alpha);

	float BandW = 26.0f * Scale;
	float BandH = 5.0f * Scale;
	Graphics()->SetColor4(GoldShadow, GoldBase, GoldHighlight, GoldBase);
	IGraphics::CFreeformItem Band(
		CrownBase + vec2(-BandW * 0.5f, -BandH),
		CrownBase + vec2(BandW * 0.5f, -BandH),
		CrownBase + vec2(BandW * 0.5f, 0.0f),
		CrownBase + vec2(-BandW * 0.5f, 0.0f));
	Graphics()->QuadsDrawFreeform(&Band, 1);

	float aPeakX[5] = {-12.0f, -6.0f, 0.0f, 6.0f, 12.0f};
	float aPeakH[5] = {11.0f, 14.5f, 18.0f, 14.5f, 11.0f};

	for(int i = 0; i < 5; ++i)
	{
		vec2 PeakTip = CrownBase + vec2(aPeakX[i] * Scale, -aPeakH[i] * Scale);
		vec2 PeakL = CrownBase + vec2((aPeakX[i] - 2.8f) * Scale, -BandH);
		vec2 PeakR = CrownBase + vec2((aPeakX[i] + 2.8f) * Scale, -BandH);

		Graphics()->SetColor4(GoldHighlight, GoldBase, GoldShadow, GoldBase);
		IGraphics::CFreeformItem Peak(PeakTip, PeakTip, PeakR, PeakL);
		Graphics()->QuadsDrawFreeform(&Peak, 1);

		Graphics()->SetColor(GoldHighlight);
		Graphics()->DrawCircle(PeakTip.x, PeakTip.y, 2.0f * Scale, 8);
	}

	for(int i = 0; i < 3; ++i)
	{
		float GemX = ((float)(i - 1) * 8.0f) * Scale;
		vec2 GemPos = CrownBase + vec2(GemX, -BandH * 0.5f);
		Graphics()->SetColor(JewelCol);
		Graphics()->DrawCircle(GemPos.x, GemPos.y, 2.0f * Scale, 8);
		Graphics()->SetColor(ColorRGBA(1.0f, 1.0f, 1.0f, 0.9f * Alpha));
		Graphics()->DrawCircle(GemPos.x - 0.5f * Scale, GemPos.y - 0.5f * Scale, 0.8f * Scale, 6);
	}

	vec2 MainGemPos = CrownBase + vec2(0.0f, -10.0f * Scale);
	Graphics()->SetColor(JewelCol);
	Graphics()->DrawCircle(MainGemPos.x, MainGemPos.y, 2.6f * Scale, 8);
	Graphics()->SetColor(ColorRGBA(1.0f, 1.0f, 1.0f, 0.95f * Alpha));
	Graphics()->DrawCircle(MainGemPos.x - 0.7f * Scale, MainGemPos.y - 0.7f * Scale, 1.0f * Scale, 6);

	Graphics()->QuadsEnd();
}

void CArgon::RenderTeeOrbiters(vec2 BodyPos, vec2 Dir, int ClientId, float Alpha, float Scale, bool InFront)
{
	if(!g_Config.m_ClArgonAccessories || !g_Config.m_ClArgonAccessoriesOrbiters)
		return;

	int LocalMain = GameClient()->m_aLocalIds[0];
	int LocalDummy = GameClient()->m_aLocalIds[1];
	bool IsSelf = (ClientId == -2 || ClientId == LocalMain || (LocalDummy >= 0 && ClientId == LocalDummy));
	bool IsFriend = (ClientId >= 0 && ClientId < MAX_CLIENTS && GameClient()->m_aClients[ClientId].m_Friend);

	if(!IsSelf && (!g_Config.m_ClArgonAccessoriesFriends || !IsFriend))
		return;

	ColorRGBA OrbCol = color_cast<ColorRGBA>(ColorHSLA(g_Config.m_ClArgonAccessoriesOrbitersColor));
	OrbCol.a *= Alpha;
	ColorRGBA CoreCol(
		std::min(1.0f, OrbCol.r * 0.35f + 0.65f),
		std::min(1.0f, OrbCol.g * 0.35f + 0.65f),
		std::min(1.0f, OrbCol.b * 0.35f + 0.65f),
		OrbCol.a);

	float Time = (float)Client()->GlobalTime();
	const int NumOrbs = 3;
	float RadiusX = 32.0f * Scale;
	float RadiusY = 12.0f * Scale;
	float CenterY = -3.0f * Scale;

	Graphics()->TextureClear();
	Graphics()->QuadsBegin();

	for(int i = 0; i < NumOrbs; ++i)
	{
		float Angle = Time * 3.2f + (float)i * (2.0f * pi / (float)NumOrbs);
		float SinVal = std::sin(Angle);
		bool IsFrontOrb = (SinVal >= 0.0f);

		if(IsFrontOrb != InFront)
			continue;

		vec2 OrbPos = BodyPos + vec2(std::cos(Angle) * RadiusX, CenterY + SinVal * RadiusY);

		for(int t = 3; t >= 1; --t)
		{
			float TrailAngle = Angle - (float)t * 0.16f;
			vec2 TrailPos = BodyPos + vec2(std::cos(TrailAngle) * RadiusX, CenterY + std::sin(TrailAngle) * RadiusY);
			float TrailAlpha = (1.0f - (float)t * 0.28f) * 0.5f;
			ColorRGBA TrailC(OrbCol.r, OrbCol.g, OrbCol.b, OrbCol.a * TrailAlpha);
			Graphics()->SetColor(TrailC);
			Graphics()->DrawCircle(TrailPos.x, TrailPos.y, (3.8f - (float)t * 0.8f) * Scale, 8);
		}

		ColorRGBA OuterAura(OrbCol.r, OrbCol.g, OrbCol.b, OrbCol.a * 0.45f);
		Graphics()->SetColor(OuterAura);
		Graphics()->DrawCircle(OrbPos.x, OrbPos.y, 6.0f * Scale, 12);

		Graphics()->SetColor(OrbCol);
		Graphics()->DrawCircle(OrbPos.x, OrbPos.y, 4.0f * Scale, 10);

		Graphics()->SetColor(CoreCol);
		Graphics()->DrawCircle(OrbPos.x, OrbPos.y, 1.8f * Scale, 8);
	}

	Graphics()->QuadsEnd();
}

void CArgon::RenderTeeTail(vec2 BodyPos, vec2 Dir, int ClientId, float Alpha, float Scale)
{
	if(!g_Config.m_ClArgonAccessories || !g_Config.m_ClArgonAccessoriesTail)
		return;

	int LocalMain = GameClient()->m_aLocalIds[0];
	int LocalDummy = GameClient()->m_aLocalIds[1];
	bool IsSelf = (ClientId == -2 || ClientId == LocalMain || (LocalDummy >= 0 && ClientId == LocalDummy));
	bool IsFriend = (ClientId >= 0 && ClientId < MAX_CLIENTS && GameClient()->m_aClients[ClientId].m_Friend);

	if(!IsSelf && (!g_Config.m_ClArgonAccessoriesFriends || !IsFriend))
		return;

	ColorRGBA TailCol = color_cast<ColorRGBA>(ColorHSLA(g_Config.m_ClArgonAccessoriesTailColor));
	TailCol.a *= Alpha;

	float FacingX = 1.0f;
	if(std::abs(Dir.x) > 0.05f)
		FacingX = (Dir.x > 0.0f) ? 1.0f : -1.0f;

	vec2 TailRoot = BodyPos - vec2(FacingX * 12.0f * Scale, -8.0f * Scale);

	float Time = (float)Client()->GlobalTime();
	const int Segments = 5;
	vec2 aPoints[6];
	aPoints[0] = TailRoot;

	for(int s = 1; s <= Segments; ++s)
	{
		float Progress = (float)s / (float)Segments;
		float Wave = std::sin(Time * 5.0f - (float)s * 0.65f) * (5.5f * Progress * Scale);
		float BaseX = -FacingX * (float)s * (4.2f * Scale);
		float BaseY = -Progress * (float)s * (1.8f * Scale) + Wave;
		aPoints[s] = TailRoot + vec2(BaseX, BaseY);
	}

	Graphics()->TextureClear();
	Graphics()->QuadsBegin();

	for(int s = 0; s < Segments; ++s)
	{
		vec2 P1 = aPoints[s];
		vec2 P2 = aPoints[s + 1];
		float W1 = (3.4f - (float)s * 0.45f) * Scale;
		float W2 = (3.4f - (float)(s + 1) * 0.45f) * Scale;

		float Len = distance(P1, P2);
		if(Len <= 0.001f)
			continue;
		vec2 D = (P2 - P1) / Len;
		vec2 N(-D.y, D.x);

		ColorRGBA SegCol(
			mix(0.15f, TailCol.r, (float)s / (float)Segments),
			mix(0.15f, TailCol.g, (float)s / (float)Segments),
			mix(0.15f, TailCol.b, (float)s / (float)Segments),
			0.95f * Alpha);

		Graphics()->SetColor(SegCol);
		IGraphics::CFreeformItem Quad(P1 - N * W1, P1 + N * W1, P2 + N * W2, P2 - N * W2);
		Graphics()->QuadsDrawFreeform(&Quad, 1);
	}

	vec2 TipP = aPoints[Segments];
	vec2 PrevP = aPoints[Segments - 1];
	vec2 TipDir = normalize(TipP - PrevP);
	vec2 TipNorm(-TipDir.y, TipDir.x);

	vec2 SpadeTip = TipP + TipDir * (7.0f * Scale);
	vec2 SpadeL = TipP + TipNorm * (4.5f * Scale);
	vec2 SpadeR = TipP - TipNorm * (4.5f * Scale);

	Graphics()->SetColor(TailCol);
	IGraphics::CFreeformItem TipQuad1(SpadeTip, SpadeTip, SpadeR, TipP);
	IGraphics::CFreeformItem TipQuad2(SpadeTip, SpadeTip, TipP, SpadeL);
	Graphics()->QuadsDrawFreeform(&TipQuad1, 1);
	Graphics()->QuadsDrawFreeform(&TipQuad2, 1);

	ColorRGBA TipCore(
		std::min(1.0f, TailCol.r * 0.4f + 0.6f),
		std::min(1.0f, TailCol.g * 0.4f + 0.6f),
		std::min(1.0f, TailCol.b * 0.4f + 0.6f),
		TailCol.a);
	Graphics()->SetColor(TipCore);
	Graphics()->DrawCircle(TipP.x, TipP.y, 2.0f * Scale, 8);

	Graphics()->QuadsEnd();
}

void CArgon::RenderTeeBreasts(vec2 BodyPos, vec2 Dir, int ClientId, float Alpha, float Scale)
{
	if(!g_Config.m_ClArgonAccessories || !g_Config.m_ClArgonAccessoriesBreasts)
		return;

	int LocalMain = GameClient()->m_aLocalIds[0];
	int LocalDummy = GameClient()->m_aLocalIds[1];
	bool IsSelf = (ClientId == -2 || ClientId == LocalMain || (LocalDummy >= 0 && ClientId == LocalDummy));
	bool IsFriend = (ClientId >= 0 && ClientId < MAX_CLIENTS && GameClient()->m_aClients[ClientId].m_Friend);

	if(!IsSelf && (!g_Config.m_ClArgonAccessoriesFriends || !IsFriend))
		return;

	ColorRGBA TopCol = color_cast<ColorRGBA>(ColorHSLA(g_Config.m_ClArgonAccessoriesBreastsColor));
	TopCol.a *= Alpha;

	// Determine horizontal facing direction
	float FacingX = 0.0f;
	if(std::abs(Dir.x) > 0.04f)
		FacingX = (Dir.x > 0.0f) ? 1.0f : -1.0f;

	// Bust size factor (1: small 0.75x, 2: medium 1.0x, 3: large 1.35x, 4: oppai 1.75x)
	int SizeSetting = std::clamp(g_Config.m_ClArgonAccessoriesBreastsSize, 1, 4);
	float SizeMult = 0.65f + (float)SizeSetting * 0.28f;

	// Dynamic bounce / jiggle physics
	float Jiggle = 0.0f;
	if(g_Config.m_ClArgonAccessoriesBreastsPhysics)
	{
		float Time = (float)Client()->GlobalTime();
		Jiggle = std::sin(Time * 9.5f) * (1.2f * SizeMult * Scale);
	}

	// Cup dimensions
	float CupRadius = (6.0f * SizeMult) * Scale;
	float CupSeparation = (6.8f * SizeMult) * Scale;

	// Positioning on the front lower torso of the round Tee
	vec2 ChestCenter = BodyPos + vec2(FacingX * 6.5f * Scale, (6.0f * Scale) + Jiggle);

	// Offsets for Left and Right breasts based on facing angle
	vec2 CupL_Pos, CupR_Pos;
	if(FacingX == 0.0f)
	{
		CupL_Pos = ChestCenter + vec2(-CupSeparation * 0.5f, 0.0f);
		CupR_Pos = ChestCenter + vec2(CupSeparation * 0.5f, 0.0f);
	}
	else if(FacingX > 0.0f)
	{
		CupL_Pos = ChestCenter + vec2(-CupSeparation * 0.45f, -1.0f * Scale);
		CupR_Pos = ChestCenter + vec2(CupSeparation * 0.55f, 1.0f * Scale);
	}
	else
	{
		CupL_Pos = ChestCenter + vec2(-CupSeparation * 0.55f, 1.0f * Scale);
		CupR_Pos = ChestCenter + vec2(CupSeparation * 0.45f, -1.0f * Scale);
	}

	Graphics()->TextureClear();
	Graphics()->QuadsBegin();

	// Outer soft shadow / contour underneath cups
	ColorRGBA ShadowCol(0.12f, 0.08f, 0.10f, 0.45f * Alpha);
	Graphics()->SetColor(ShadowCol);
	Graphics()->DrawCircle(CupL_Pos.x, CupL_Pos.y + 1.8f * Scale, CupRadius + 1.2f * Scale, 16);
	Graphics()->DrawCircle(CupR_Pos.x, CupR_Pos.y + 1.8f * Scale, CupRadius + 1.2f * Scale, 16);

	// Stylized skin tone for base cup volume
	ColorRGBA SkinBase(1.0f, 0.86f, 0.80f, 0.95f * Alpha);
	ColorRGBA SkinShadow(0.92f, 0.74f, 0.70f, 0.95f * Alpha);

	// Render order: back cup first, front cup on top
	vec2 aCups[2] = {CupL_Pos, CupR_Pos};
	if(FacingX > 0.0f)
	{
		aCups[0] = CupL_Pos;
		aCups[1] = CupR_Pos;
	}
	else if(FacingX < 0.0f)
	{
		aCups[0] = CupR_Pos;
		aCups[1] = CupL_Pos;
	}

	for(int c = 0; c < 2; ++c)
	{
		vec2 Pos = aCups[c];

		// Skin base
		Graphics()->SetColor(SkinShadow);
		Graphics()->DrawCircle(Pos.x, Pos.y + 1.0f * Scale, CupRadius, 16);

		Graphics()->SetColor(SkinBase);
		Graphics()->DrawCircle(Pos.x, Pos.y, CupRadius * 0.92f, 16);

		// Bra / Bikini cup fabric
		ColorRGBA FabricShade(TopCol.r * 0.85f, TopCol.g * 0.85f, TopCol.b * 0.85f, TopCol.a);
		Graphics()->SetColor(FabricShade);
		Graphics()->DrawCircle(Pos.x, Pos.y + 1.5f * Scale, CupRadius * 0.88f, 16);

		Graphics()->SetColor(TopCol);
		Graphics()->DrawCircle(Pos.x, Pos.y + 0.5f * Scale, CupRadius * 0.80f, 16);

		// Fabric cute highlight / gleam
		ColorRGBA Highlight(
			std::min(1.0f, TopCol.r * 0.5f + 0.5f),
			std::min(1.0f, TopCol.g * 0.5f + 0.5f),
			std::min(1.0f, TopCol.b * 0.5f + 0.5f),
			0.85f * TopCol.a);
		Graphics()->SetColor(Highlight);
		Graphics()->DrawCircle(Pos.x - CupRadius * 0.25f, Pos.y - CupRadius * 0.25f, CupRadius * 0.35f, 10);
	}

	// Cleavage center connecting bow / bridge
	vec2 BridgePos = (CupL_Pos + CupR_Pos) * 0.5f;
	ColorRGBA KnotCol(
		std::min(1.0f, TopCol.r * 1.2f),
		std::min(1.0f, TopCol.g * 1.2f),
		std::min(1.0f, TopCol.b * 1.2f),
		TopCol.a);
	Graphics()->SetColor(KnotCol);
	Graphics()->DrawCircle(BridgePos.x, BridgePos.y + 1.0f * Scale, 2.2f * Scale, 8);

	Graphics()->QuadsEnd();
}

void CArgon::RenderTargetCircle()
{
	if(!g_Config.m_ClArgonTargetCircle)
		return;

	int TargetCid = -1;
	int Dummy = g_Config.m_ClDummy;
	if(m_aAimbotLocked[Dummy] && m_aAimbotTargetCid[Dummy] >= 0)
	{
		TargetCid = m_aAimbotTargetCid[Dummy];
	}
	else
	{
		int LocalCid = GameClient()->m_aLocalIds[Dummy];
		vec2 LocalPos = (LocalCid >= 0 && LocalCid < MAX_CLIENTS && GameClient()->m_Snap.m_aCharacters[LocalCid].m_Active) ?
					GameClient()->m_aClients[LocalCid].m_RenderPos :
					GameClient()->m_Camera.m_Center;

		float ClosestDist = 1200.0f;
		for(int i = 0; i < MAX_CLIENTS; ++i)
		{
			if(i == LocalCid || !GameClient()->m_Snap.m_aCharacters[i].m_Active)
				continue;
			if(GameClient()->m_aClients[i].m_Friend)
				continue;
			vec2 Pos = GameClient()->m_aClients[i].m_RenderPos;
			float d = distance(LocalPos, Pos);
			if(d < ClosestDist)
			{
				ClosestDist = d;
				TargetCid = i;
			}
		}
	}

	if(TargetCid < 0 || TargetCid >= MAX_CLIENTS || !GameClient()->m_Snap.m_aCharacters[TargetCid].m_Active)
		return;

	vec2 TargetPos = GameClient()->m_aClients[TargetCid].m_RenderPos;
	float Time = (float)Client()->GlobalTime();

	ColorRGBA RingCol;
	if(g_Config.m_ClArgonTargetCircleRainbow)
	{
		float Hue = std::fmod(Time * 0.45f, 1.0f);
		RingCol = color_cast<ColorRGBA>(ColorHSLA(Hue, 0.95f, 0.58f));
	}
	else
	{
		RingCol = color_cast<ColorRGBA>(ColorHSLA(g_Config.m_ClArgonTargetCircleColor));
	}

	// Holographic oscillating height (Minecraft KillAura Target Ring style)
	float FloatOffset = std::sin(Time * 4.0f) * 8.0f;
	vec2 RingCenter = TargetPos + vec2(0.0f, FloatOffset);

	const float BaseRadius = 38.0f + std::sin(Time * 5.0f) * 2.5f;
	const int Segments = 36;
	const float Step = (2.0f * pi) / (float)Segments;

	Graphics()->BlendAdditive();
	Graphics()->TextureClear();
	Graphics()->QuadsBegin();

	// 1. Soft vertical holographic cylinder column glow
	ColorRGBA BeamCol(RingCol.r, RingCol.g, RingCol.b, RingCol.a * 0.12f);
	Graphics()->SetColor(BeamCol);
	for(int s = 0; s < Segments; ++s)
	{
		float a1 = (float)s * Step;
		float a2 = (float)(s + 1) * Step;
		vec2 p1_bot = RingCenter + vec2(std::cos(a1) * BaseRadius, std::sin(a1) * (BaseRadius * 0.38f));
		vec2 p2_bot = RingCenter + vec2(std::cos(a2) * BaseRadius, std::sin(a2) * (BaseRadius * 0.38f));
		vec2 p1_top = p1_bot + vec2(0.0f, -32.0f);
		vec2 p2_top = p2_bot + vec2(0.0f, -32.0f);
		IGraphics::CFreeformItem Wall(p1_bot, p2_bot, p2_top, p1_top);
		Graphics()->QuadsDrawFreeform(&Wall, 1);
	}

	// 2. Outer Rotating Segmented Neon Ring
	float Rot1 = Time * 2.4f;
	const float OuterR = BaseRadius;
	const float OuterThick = 2.8f;
	for(int s = 0; s < Segments; ++s)
	{
		if((s % 3) == 2)
			continue;

		float a1 = Rot1 + (float)s * Step;
		float a2 = Rot1 + (float)(s + 1) * Step;
		vec2 d1(std::cos(a1), std::sin(a1) * 0.38f);
		vec2 d2(std::cos(a2), std::sin(a2) * 0.38f);

		ColorRGBA SegCol(RingCol.r, RingCol.g, RingCol.b, RingCol.a * 0.85f);
		Graphics()->SetColor(SegCol);
		IGraphics::CFreeformItem Quad(
			RingCenter + d1 * (OuterR - OuterThick),
			RingCenter + d2 * (OuterR - OuterThick),
			RingCenter + d2 * (OuterR + OuterThick),
			RingCenter + d1 * (OuterR + OuterThick));
		Graphics()->QuadsDrawFreeform(&Quad, 1);
	}

	// 3. Inner Counter-Rotating Concentric Ring
	float Rot2 = -Time * 1.8f;
	const float InnerR = BaseRadius * 0.68f;
	const float InnerThick = 2.0f;
	ColorRGBA InnerCol(
		std::min(1.0f, RingCol.r * 0.4f + 0.6f),
		std::min(1.0f, RingCol.g * 0.4f + 0.6f),
		std::min(1.0f, RingCol.b * 0.4f + 0.6f),
		RingCol.a * 0.95f);
	Graphics()->SetColor(InnerCol);
	for(int s = 0; s < Segments; ++s)
	{
		if((s % 4) == 3)
			continue;
		float a1 = Rot2 + (float)s * Step;
		float a2 = Rot2 + (float)(s + 1) * Step;
		vec2 d1(std::cos(a1), std::sin(a1) * 0.38f);
		vec2 d2(std::cos(a2), std::sin(a2) * 0.38f);
		IGraphics::CFreeformItem Quad(
			RingCenter + d1 * (InnerR - InnerThick),
			RingCenter + d2 * (InnerR - InnerThick),
			RingCenter + d2 * (InnerR + InnerThick),
			RingCenter + d1 * (InnerR + InnerThick));
		Graphics()->QuadsDrawFreeform(&Quad, 1);
	}

	// 4. 4 Rotating Arrowhead Ticks at 90-degree intervals
	for(int k = 0; k < 4; ++k)
	{
		float a = Rot1 + (float)k * (0.5f * pi);
		vec2 d(std::cos(a), std::sin(a) * 0.38f);
		vec2 Tip = RingCenter + d * (OuterR + 7.0f);
		vec2 BasePt = RingCenter + d * (OuterR + 1.0f);
		vec2 Norm(-std::sin(a) * 0.38f, std::cos(a));
		vec2 WingL = BasePt + Norm * 4.5f;
		vec2 WingR = BasePt - Norm * 4.5f;

		Graphics()->SetColor(InnerCol);
		IGraphics::CFreeformItem Arrow(Tip, WingL, BasePt, WingR);
		Graphics()->QuadsDrawFreeform(&Arrow, 1);
	}

	Graphics()->QuadsEnd();
	Graphics()->BlendNormal();
}

void CArgon::RenderMovementTrail()
{
	if(!g_Config.m_ClArgonMovementTrail)
	{
		m_vMovementTrail.clear();
		return;
	}

	int LocalId = GameClient()->m_aLocalIds[g_Config.m_ClDummy];
	if(LocalId < 0 || LocalId >= MAX_CLIENTS || !GameClient()->m_Snap.m_aCharacters[LocalId].m_Active)
		return;

	vec2 CurPos = GameClient()->m_aClients[LocalId].m_RenderPos;
	float CurTime = (float)Client()->GlobalTime();

	if(m_vMovementTrail.empty() || distance(m_vMovementTrail.back().m_Pos, CurPos) >= 3.5f)
	{
		m_vMovementTrail.push_back({CurPos, CurTime});
	}

	const float MaxTrailLife = 0.85f;
	while(!m_vMovementTrail.empty() && (CurTime - m_vMovementTrail.front().m_Time) > MaxTrailLife)
	{
		m_vMovementTrail.erase(m_vMovementTrail.begin());
	}

	if(m_vMovementTrail.size() < 2)
		return;

	ColorRGBA BaseCol;
	if(!g_Config.m_ClArgonMovementTrailRainbow)
	{
		BaseCol = color_cast<ColorRGBA>(ColorHSLA(g_Config.m_ClArgonMovementTrailColor));
	}

	Graphics()->BlendAdditive();
	Graphics()->TextureClear();
	Graphics()->QuadsBegin();

	const size_t NumPts = m_vMovementTrail.size();
	for(size_t i = 0; i + 1 < NumPts; ++i)
	{
		vec2 P1 = m_vMovementTrail[i].m_Pos;
		vec2 P2 = m_vMovementTrail[i + 1].m_Pos;
		float Age1 = CurTime - m_vMovementTrail[i].m_Time;
		float Age2 = CurTime - m_vMovementTrail[i + 1].m_Time;

		float Frac1 = std::clamp(1.0f - (Age1 / MaxTrailLife), 0.0f, 1.0f);
		float Frac2 = std::clamp(1.0f - (Age2 / MaxTrailLife), 0.0f, 1.0f);

		float Len = distance(P1, P2);
		if(Len < 0.001f)
			continue;
		vec2 D = (P2 - P1) / Len;
		vec2 N(-D.y, D.x);

		float W1 = Frac1 * 12.0f;
		float W2 = Frac2 * 12.0f;

		ColorRGBA C1 = BaseCol;
		ColorRGBA C2 = BaseCol;
		if(g_Config.m_ClArgonMovementTrailRainbow)
		{
			float Hue1 = std::fmod(CurTime * 0.4f + (float)i * 0.04f, 1.0f);
			float Hue2 = std::fmod(CurTime * 0.4f + (float)(i + 1) * 0.04f, 1.0f);
			C1 = color_cast<ColorRGBA>(ColorHSLA(Hue1, 0.95f, 0.58f));
			C2 = color_cast<ColorRGBA>(ColorHSLA(Hue2, 0.95f, 0.58f));
		}

		ColorRGBA Glow1(C1.r, C1.g, C1.b, C1.a * 0.35f * Frac1);
		ColorRGBA Glow2(C2.r, C2.g, C2.b, C2.a * 0.35f * Frac2);
		Graphics()->SetColor(Glow1);
		IGraphics::CFreeformItem GlowQuad(P1 - N * W1, P1 + N * W1, P2 + N * W2, P2 - N * W2);
		Graphics()->QuadsDrawFreeform(&GlowQuad, 1);

		ColorRGBA Core1(
			std::min(1.0f, C1.r * 0.4f + 0.6f),
			std::min(1.0f, C1.g * 0.4f + 0.6f),
			std::min(1.0f, C1.b * 0.4f + 0.6f),
			C1.a * 0.90f * Frac1);
		Graphics()->SetColor(Core1);
		IGraphics::CFreeformItem CoreQuad(P1 - N * (W1 * 0.35f), P1 + N * (W1 * 0.35f), P2 + N * (W2 * 0.35f), P2 - N * (W2 * 0.35f));
		Graphics()->QuadsDrawFreeform(&CoreQuad, 1);
	}

	Graphics()->QuadsEnd();
	Graphics()->BlendNormal();
}

void CArgon::RenderOffscreenArrows()
{
	if(!g_Config.m_ClArgonOffscreenArrows)
		return;

	int LocalId = GameClient()->m_aLocalIds[g_Config.m_ClDummy];
	if(LocalId < 0 || LocalId >= MAX_CLIENTS || !GameClient()->m_Snap.m_aCharacters[LocalId].m_Active)
		return;

	vec2 LocalPos = GameClient()->m_aClients[LocalId].m_RenderPos;

	const CScreenRect WorldScreen = Graphics()->GetScreen();

	CScreenRect SavedScreen = Graphics()->GetScreen();
	float ScreenH = 600.0f;
	float ScreenW = ScreenH * Graphics()->ScreenAspect();
	Graphics()->MapScreenToSize(ScreenW, ScreenH);
	vec2 ScreenCenter(ScreenW * 0.5f, ScreenH * 0.5f);

	ColorRGBA BaseCol = color_cast<ColorRGBA>(ColorHSLA(g_Config.m_ClArgonOffscreenArrowsColor));
	float ArrowRadius = std::clamp((float)g_Config.m_ClArgonOffscreenArrowsRadius, 80.0f, std::min(ScreenW, ScreenH) * 0.48f);

	Graphics()->TextureClear();
	Graphics()->QuadsBegin();

	for(int i = 0; i < MAX_CLIENTS; ++i)
	{
		if(i == LocalId || !GameClient()->m_Snap.m_aCharacters[i].m_Active)
			continue;
		if(GameClient()->m_aClients[i].m_Team == TEAM_SPECTATORS)
			continue;
		if(GameClient()->m_aClients[i].m_Friend)
			continue;

		vec2 EnemyPos = GameClient()->m_aClients[i].m_RenderPos;
		float Dist = distance(LocalPos, EnemyPos);
		if(Dist > 3000.0f)
			continue;

		const float Margin = 32.0f;
		bool IsOnScreen = (EnemyPos.x >= WorldScreen.m_TopLeft.x - Margin && EnemyPos.x <= WorldScreen.m_BottomRight.x + Margin &&
				   EnemyPos.y >= WorldScreen.m_TopLeft.y - Margin && EnemyPos.y <= WorldScreen.m_BottomRight.y + Margin);
		if(IsOnScreen)
			continue;

		vec2 Diff = EnemyPos - LocalPos;
		if(length(Diff) < 1.0f)
			continue;
		vec2 Dir = normalize(Diff);
		vec2 Norm(-Dir.y, Dir.x);

		vec2 ArrowPos = ScreenCenter + Dir * ArrowRadius;
		vec2 Tip = ArrowPos + Dir * 16.0f;
		vec2 BaseL = ArrowPos - Dir * 6.0f + Norm * 11.0f;
		vec2 BaseR = ArrowPos - Dir * 6.0f - Norm * 11.0f;
		vec2 InnerCut = ArrowPos + Dir * 1.5f;

		bool IsWar = IsWarPlayer(i);
		ColorRGBA ArrowCol = IsWar ? ColorRGBA(1.0f, 0.15f, 0.15f, 0.95f) : BaseCol;

		float Proximity = std::clamp(1.0f - (Dist / 1800.0f), 0.35f, 1.0f);
		ArrowCol.a *= Proximity;

		Graphics()->SetColor(ArrowCol);
		IGraphics::CFreeformItem WingL(Tip, BaseL, InnerCut, Tip);
		IGraphics::CFreeformItem WingR(Tip, InnerCut, BaseR, Tip);
		Graphics()->QuadsDrawFreeform(&WingL, 1);
		Graphics()->QuadsDrawFreeform(&WingR, 1);
	}

	Graphics()->QuadsEnd();

	for(int i = 0; i < MAX_CLIENTS; ++i)
	{
		if(i == LocalId || !GameClient()->m_Snap.m_aCharacters[i].m_Active)
			continue;
		if(GameClient()->m_aClients[i].m_Team == TEAM_SPECTATORS || GameClient()->m_aClients[i].m_Friend)
			continue;

		vec2 EnemyPos = GameClient()->m_aClients[i].m_RenderPos;
		float Dist = distance(LocalPos, EnemyPos);
		if(Dist > 3000.0f)
			continue;

		const float Margin = 32.0f;
		if(EnemyPos.x >= WorldScreen.m_TopLeft.x - Margin && EnemyPos.x <= WorldScreen.m_BottomRight.x + Margin &&
			EnemyPos.y >= WorldScreen.m_TopLeft.y - Margin && EnemyPos.y <= WorldScreen.m_BottomRight.y + Margin)
			continue;

		vec2 Dir = normalize(EnemyPos - LocalPos);
		vec2 TextPos = ScreenCenter + Dir * (ArrowRadius - 16.0f);

		char aDistStr[32];
		str_format(aDistStr, sizeof(aDistStr), "%dm", (int)(Dist / 32.0f));
		TextRender()->TextColor(1.0f, 1.0f, 1.0f, 0.85f);
		TextRender()->Text(TextPos.x - 10.0f, TextPos.y - 6.0f, 10.0f, aDistStr, -1.0f);
	}

	TextRender()->TextColor(1.0f, 1.0f, 1.0f, 1.0f);
	Graphics()->MapScreen(SavedScreen);
}

void CArgon::TriggerSoundEsp(vec2 Pos, int SoundId)
{
	if(!g_Config.m_ClArgonSoundEsp)
		return;

	float CurTime = (float)Client()->GlobalTime();
	for(const auto &Pulse : m_vSoundPulses)
	{
		if(distance(Pulse.m_Pos, Pos) < 24.0f && (CurTime - Pulse.m_Time) < 0.20f)
			return;
	}

	if(m_vSoundPulses.size() >= 32)
		m_vSoundPulses.erase(m_vSoundPulses.begin());

	m_vSoundPulses.push_back({Pos, CurTime, SoundId});
}

void CArgon::RenderSoundEsp()
{
	if(!g_Config.m_ClArgonSoundEsp || m_vSoundPulses.empty())
		return;

	float CurTime = (float)Client()->GlobalTime();
	const float MaxLife = 1.35f;
	const float MaxRadius = (float)std::clamp(g_Config.m_ClArgonSoundEspRadius, 50, 600);

	while(!m_vSoundPulses.empty() && (CurTime - m_vSoundPulses.front().m_Time) > MaxLife)
		m_vSoundPulses.erase(m_vSoundPulses.begin());

	if(m_vSoundPulses.empty())
		return;

	int LocalId = GameClient()->m_aLocalIds[g_Config.m_ClDummy];
	vec2 LocalPos = (LocalId >= 0 && LocalId < MAX_CLIENTS && GameClient()->m_Snap.m_aCharacters[LocalId].m_Active) ?
				GameClient()->m_aClients[LocalId].m_RenderPos :
				GameClient()->m_Camera.m_Center;

	ColorRGBA BaseColor;
	if(!g_Config.m_ClArgonSoundEspRainbow)
		BaseColor = color_cast<ColorRGBA>(ColorHSLA(g_Config.m_ClArgonSoundEspColor));

	Graphics()->BlendAdditive();
	Graphics()->TextureClear();
	Graphics()->QuadsBegin();

	const int Segments = 36;
	const float Step = (2.0f * pi) / (float)Segments;

	for(const auto &Pulse : m_vSoundPulses)
	{
		float Age = CurTime - Pulse.m_Time;
		float Progress = std::clamp(Age / MaxLife, 0.0f, 1.0f);
		float EaseProgress = std::sin(Progress * (pi * 0.5f));
		float Radius = EaseProgress * MaxRadius;
		float Alpha = (1.0f - Progress);

		ColorRGBA Color = BaseColor;
		if(g_Config.m_ClArgonSoundEspRainbow)
		{
			float Hue = std::fmod(Pulse.m_Time * 0.35f, 1.0f);
			Color = color_cast<ColorRGBA>(ColorHSLA(Hue, 0.95f, 0.60f, 1.0f));
		}

		// 1. Center acoustic shockwave core
		ColorRGBA CenterCol(1.0f, 1.0f, 1.0f, Alpha * 0.85f);
		Graphics()->SetColor(CenterCol);
		Graphics()->DrawCircle(Pulse.m_Pos.x, Pulse.m_Pos.y, 4.5f * (1.0f - Progress * 0.6f), 12);

		// 2. Primary 3D ground-perspective elliptical ripple
		float Thick1 = 3.2f * (1.0f - Progress * 0.55f);
		ColorRGBA RingCol(Color.r, Color.g, Color.b, Color.a * Alpha * 0.75f);
		Graphics()->SetColor(RingCol);
		for(int s = 0; s < Segments; ++s)
		{
			float a1 = (float)s * Step;
			float a2 = (float)(s + 1) * Step;
			vec2 d1(std::cos(a1), std::sin(a1) * 0.55f);
			vec2 d2(std::cos(a2), std::sin(a2) * 0.55f);

			IGraphics::CFreeformItem Quad(
				Pulse.m_Pos + d1 * (Radius - Thick1),
				Pulse.m_Pos + d2 * (Radius - Thick1),
				Pulse.m_Pos + d2 * (Radius + Thick1),
				Pulse.m_Pos + d1 * (Radius + Thick1));
			Graphics()->QuadsDrawFreeform(&Quad, 1);
		}

		// 3. Harmonic trailing pressure wave
		if(Progress > 0.12f)
		{
			float EchoRadius = Radius * 0.60f;
			float EchoThick = 1.6f * (1.0f - Progress);
			ColorRGBA EchoCol(
				std::min(1.0f, Color.r * 0.5f + 0.5f),
				std::min(1.0f, Color.g * 0.5f + 0.5f),
				std::min(1.0f, Color.b * 0.5f + 0.5f),
				Color.a * Alpha * 0.45f);
			Graphics()->SetColor(EchoCol);
			for(int s = 0; s < Segments; ++s)
			{
				if((s % 2) != 0)
					continue;
				float a1 = (float)s * Step;
				float a2 = (float)(s + 1) * Step;
				vec2 d1(std::cos(a1), std::sin(a1) * 0.55f);
				vec2 d2(std::cos(a2), std::sin(a2) * 0.55f);

				IGraphics::CFreeformItem Quad(
					Pulse.m_Pos + d1 * (EchoRadius - EchoThick),
					Pulse.m_Pos + d2 * (EchoRadius - EchoThick),
					Pulse.m_Pos + d2 * (EchoRadius + EchoThick),
					Pulse.m_Pos + d1 * (EchoRadius + EchoThick));
				Graphics()->QuadsDrawFreeform(&Quad, 1);
			}
		}

		// 4. Directional radar range tick marks (4 cardinal + rotating acoustic ticks)
		float RotTickAngle = Age * 2.2f;
		for(int k = 0; k < 6; ++k)
		{
			float a = (float)k * (pi / 3.0f) + RotTickAngle;
			vec2 d(std::cos(a), std::sin(a) * 0.55f);
			vec2 p1 = Pulse.m_Pos + d * (Radius - 4.5f);
			vec2 p2 = Pulse.m_Pos + d * (Radius + 7.5f);
			vec2 n(-d.y, d.x);
			ColorRGBA TickCol(Color.r, Color.g, Color.b, Alpha * 0.65f);
			Graphics()->SetColor(TickCol);
			IGraphics::CFreeformItem Tick(p1 - n * 1.4f, p1 + n * 1.4f, p2 + n * 1.4f, p2 - n * 1.4f);
			Graphics()->QuadsDrawFreeform(&Tick, 1);
		}

		// 5. Floating high-tech audio spectrum equalizer bars
		const int NumBars = 7;
		const float BarWidth = 3.0f;
		const float BarGap = 2.0f;
		const float TotalEqW = NumBars * BarWidth + (NumBars - 1) * BarGap;
		float EqStartX = Pulse.m_Pos.x - TotalEqW * 0.5f;
		float EqBaseY = Pulse.m_Pos.y - 32.0f - Progress * 14.0f;

		for(int b = 0; b < NumBars; ++b)
		{
			float BarFreq = std::sin(CurTime * 14.0f + b * 1.35f + Pulse.m_Time) * 0.5f + 0.5f;
			float BarH = (4.0f + BarFreq * 16.0f) * Alpha;

			float Bx = EqStartX + b * (BarWidth + BarGap);
			float By = EqBaseY - BarH;

			ColorRGBA BarCol = (b >= 5) ?
						   ColorRGBA(1.0f, 0.3f, 0.45f, Alpha * 0.85f) :
						   ((b >= 3) ? ColorRGBA(0.2f, 0.95f, 0.65f, Alpha * 0.85f) : ColorRGBA(0.2f, 0.75f, 1.0f, Alpha * 0.85f));

			Graphics()->SetColor(BarCol);
			IGraphics::CFreeformItem EqQuad(
				vec2(Bx, By), vec2(Bx + BarWidth, By),
				vec2(Bx + BarWidth, EqBaseY), vec2(Bx, EqBaseY));
			Graphics()->QuadsDrawFreeform(&EqQuad, 1);
		}
	}

	Graphics()->QuadsEnd();
	Graphics()->BlendNormal();

	// Render tactical sound identification badges
	for(const auto &Pulse : m_vSoundPulses)
	{
		float Age = CurTime - Pulse.m_Time;
		float Progress = std::clamp(Age / MaxLife, 0.0f, 1.0f);
		float Alpha = (1.0f - Progress);
		if(Alpha < 0.12f)
			continue;

		float DistMeters = distance(LocalPos, Pulse.m_Pos) / 32.0f;
		const char *pLabel = "ACOUSTIC";
		switch(Pulse.m_SoundId)
		{
		case SOUND_PLAYER_JUMP: pLabel = "AIR JUMP"; break;
		case SOUND_GUN_FIRE: pLabel = "GUNFIRE"; break;
		case SOUND_SHOTGUN_FIRE: pLabel = "SHOTGUN"; break;
		case SOUND_GRENADE_FIRE: pLabel = "GRENADE"; break;
		case SOUND_LASER_FIRE: pLabel = "LASER RIFLE"; break;
		case SOUND_HAMMER_FIRE:
		case SOUND_HAMMER_HIT: pLabel = "HAMMER"; break;
		case SOUND_HOOK_ATTACH_GROUND:
		case SOUND_HOOK_ATTACH_PLAYER: pLabel = "HOOK ATTACH"; break;
		case SOUND_PLAYER_DIE: pLabel = "TERMINATION"; break;
		case SOUND_HIT:
		case SOUND_PLAYER_PAIN_SHORT:
		case SOUND_PLAYER_PAIN_LONG: pLabel = "IMPACT HIT"; break;
		default: break;
		}

		char aTag[64];
		str_format(aTag, sizeof(aTag), "%s [%.1fm]", pLabel, DistMeters);
		float FontSize = 8.5f;
		float Tw = TextRender()->TextWidth(FontSize, aTag, -1, -1.0f);
		vec2 TextPos = Pulse.m_Pos + vec2(-Tw * 0.5f, -22.0f - Progress * 14.0f);

		CUIRect BadgeRect;
		BadgeRect.x = TextPos.x - 4.0f;
		BadgeRect.y = TextPos.y - 2.0f;
		BadgeRect.w = Tw + 8.0f;
		BadgeRect.h = FontSize + 4.0f;
		BadgeRect.Draw(ColorRGBA(0.02f, 0.05f, 0.09f, 0.82f * Alpha), IGraphics::CORNER_ALL, 3.0f);

		TextRender()->TextColor(0.2f, 0.85f, 1.0f, 0.95f * Alpha);
		TextRender()->Text(TextPos.x, TextPos.y, FontSize, aTag, -1.0f);
	}
	TextRender()->TextColor(1.0f, 1.0f, 1.0f, 1.0f);
}

void CArgon::TriggerAirJumpRings(vec2 Pos)
{
	if(!g_Config.m_ClArgonAirJumpRings)
		return;

	if(m_vAirJumpRings.size() >= 24)
		m_vAirJumpRings.erase(m_vAirJumpRings.begin());

	m_vAirJumpRings.push_back({Pos, (float)Client()->GlobalTime()});
}

void CArgon::RenderAirJumpRings()
{
	if(!g_Config.m_ClArgonAirJumpRings || m_vAirJumpRings.empty())
		return;

	float CurTime = (float)Client()->GlobalTime();
	const float MaxLife = 0.58f;

	while(!m_vAirJumpRings.empty() && (CurTime - m_vAirJumpRings.front().m_Time) > MaxLife)
		m_vAirJumpRings.erase(m_vAirJumpRings.begin());

	if(m_vAirJumpRings.empty())
		return;

	ColorRGBA BaseColor;
	if(!g_Config.m_ClArgonAirJumpRingsRainbow)
		BaseColor = color_cast<ColorRGBA>(ColorHSLA(g_Config.m_ClArgonAirJumpRingsColor));

	Graphics()->BlendAdditive();
	Graphics()->TextureClear();
	Graphics()->QuadsBegin();

	const int Segments = 28;
	const float Step = (2.0f * pi) / (float)Segments;

	for(const auto &Ring : m_vAirJumpRings)
	{
		float Age = CurTime - Ring.m_Time;
		float Progress = std::clamp(Age / MaxLife, 0.0f, 1.0f);
		float Ease = std::sin(Progress * (pi * 0.5f));
		float Radius = Ease * 52.0f;
		float Alpha = (1.0f - Progress);

		ColorRGBA Col = BaseColor;
		if(g_Config.m_ClArgonAirJumpRingsRainbow)
		{
			float Hue = std::fmod(Ring.m_Time * 0.4f, 1.0f);
			Col = color_cast<ColorRGBA>(ColorHSLA(Hue, 0.95f, 0.58f));
		}

		// 1. Primary shockwave compression ring
		float Thick = 3.6f * (1.0f - Progress * 0.55f);
		ColorRGBA OuterCol(Col.r, Col.g, Col.b, Col.a * Alpha * 0.90f);
		Graphics()->SetColor(OuterCol);
		for(int s = 0; s < Segments; ++s)
		{
			float a1 = (float)s * Step;
			float a2 = (float)(s + 1) * Step;
			vec2 d1(std::cos(a1), std::sin(a1) * 0.38f);
			vec2 d2(std::cos(a2), std::sin(a2) * 0.38f);

			IGraphics::CFreeformItem Quad(
				Ring.m_Pos + d1 * (Radius - Thick),
				Ring.m_Pos + d2 * (Radius - Thick),
				Ring.m_Pos + d2 * (Radius + Thick),
				Ring.m_Pos + d1 * (Radius + Thick));
			Graphics()->QuadsDrawFreeform(&Quad, 1);
		}

		// 2. Inner high-energy refraction halo
		float InnerRadius = Radius * 0.58f;
		ColorRGBA InnerCol(
			std::min(1.0f, Col.r * 0.3f + 0.7f),
			std::min(1.0f, Col.g * 0.3f + 0.7f),
			std::min(1.0f, Col.b * 0.3f + 0.7f),
			Col.a * Alpha * 0.95f);
		Graphics()->SetColor(InnerCol);
		for(int s = 0; s < Segments; ++s)
		{
			if((s % 3) == 0)
				continue;
			float a1 = (float)s * Step;
			float a2 = (float)(s + 1) * Step;
			vec2 d1(std::cos(a1), std::sin(a1) * 0.38f);
			vec2 d2(std::cos(a2), std::sin(a2) * 0.38f);

			IGraphics::CFreeformItem Quad(
				Ring.m_Pos + d1 * (InnerRadius - 1.8f),
				Ring.m_Pos + d2 * (InnerRadius - 1.8f),
				Ring.m_Pos + d2 * (InnerRadius + 1.8f),
				Ring.m_Pos + d1 * (InnerRadius + 1.8f));
			Graphics()->QuadsDrawFreeform(&Quad, 1);
		}

		// 3. Central luminous compression flash
		float CoreSize = 8.0f * (1.0f - Progress);
		Graphics()->SetColor(1.0f, 1.0f, 1.0f, Alpha * 0.95f);
		IGraphics::CFreeformItem Core(
			Ring.m_Pos + vec2(-CoreSize, 0.0f),
			Ring.m_Pos + vec2(0.0f, -CoreSize * 0.5f),
			Ring.m_Pos + vec2(CoreSize, 0.0f),
			Ring.m_Pos + vec2(0.0f, CoreSize * 0.5f));
		Graphics()->QuadsDrawFreeform(&Core, 1);

		// 4. Downward kinetic thrust smoke/vapor puffs
		for(int j = 0; j < 5; ++j)
		{
			float JetOffsetX = ((float)j - 2.0f) * 7.0f;
			float JetOffsetY = Progress * 22.0f + (float)j * 1.5f;
			float JetSize = (4.0f + Progress * 6.0f);
			Graphics()->SetColor(Col.r, Col.g, Col.b, Alpha * 0.45f);
			Graphics()->DrawCircle(Ring.m_Pos.x + JetOffsetX, Ring.m_Pos.y + JetOffsetY, JetSize, 10);
		}

		// 5. Orbiting celestial spark flares
		for(int k = 0; k < 8; ++k)
		{
			float SparkAngle = (float)k * (pi / 4.0f) + Progress * 1.4f;
			float SparkDist = Radius * 0.85f;
			vec2 SparkPos = Ring.m_Pos + vec2(std::cos(SparkAngle) * SparkDist, std::sin(SparkAngle) * SparkDist * 0.38f + Progress * 16.0f);
			Graphics()->SetColor(InnerCol);
			Graphics()->DrawCircle(SparkPos.x, SparkPos.y, 2.2f * (1.0f - Progress), 8);
		}
	}

	Graphics()->QuadsEnd();
	Graphics()->BlendNormal();
}

void CArgon::TriggerLaserShockwave(vec2 Pos)
{
	if(!g_Config.m_ClArgonLaserShockwave)
		return;

	float CurTime = (float)Client()->GlobalTime();
	for(const auto &Sw : m_vLaserShockwaves)
	{
		if(distance(Sw.m_Pos, Pos) < 16.0f && (CurTime - Sw.m_Time) < 0.10f)
			return;
	}

	if(m_vLaserShockwaves.size() >= 32)
		m_vLaserShockwaves.erase(m_vLaserShockwaves.begin());

	m_vLaserShockwaves.push_back({Pos, CurTime});
}

void CArgon::RenderLaserShockwaves()
{
	if(!g_Config.m_ClArgonLaserShockwave || m_vLaserShockwaves.empty())
		return;

	float CurTime = (float)Client()->GlobalTime();
	const float MaxLife = 0.45f;

	while(!m_vLaserShockwaves.empty() && (CurTime - m_vLaserShockwaves.front().m_Time) > MaxLife)
		m_vLaserShockwaves.erase(m_vLaserShockwaves.begin());

	if(m_vLaserShockwaves.empty())
		return;

	ColorRGBA Col = color_cast<ColorRGBA>(ColorHSLA(g_Config.m_ClArgonLaserShockwaveColor));

	Graphics()->BlendAdditive();
	Graphics()->TextureClear();
	Graphics()->QuadsBegin();

	const int Segments = 28;
	const float Step = (2.0f * pi) / (float)Segments;

	for(const auto &Sw : m_vLaserShockwaves)
	{
		float Age = CurTime - Sw.m_Time;
		float Progress = std::clamp(Age / MaxLife, 0.0f, 1.0f);
		float Ease = std::sin(Progress * (pi * 0.5f));
		float Radius = Ease * 48.0f;
		float Alpha = (1.0f - Progress);

		// 1. Outer high-energy plasma shockwave
		float Thick = 3.2f * (1.0f - Progress * 0.65f);
		ColorRGBA RingCol(Col.r, Col.g, Col.b, Col.a * Alpha * 0.95f);
		Graphics()->SetColor(RingCol);

		for(int s = 0; s < Segments; ++s)
		{
			float a1 = (float)s * Step;
			float a2 = (float)(s + 1) * Step;
			vec2 d1(std::cos(a1), std::sin(a1));
			vec2 d2(std::cos(a2), std::sin(a2));

			IGraphics::CFreeformItem Quad(
				Sw.m_Pos + d1 * (Radius - Thick),
				Sw.m_Pos + d2 * (Radius - Thick),
				Sw.m_Pos + d2 * (Radius + Thick),
				Sw.m_Pos + d1 * (Radius + Thick));
			Graphics()->QuadsDrawFreeform(&Quad, 1);
		}

		// 2. Hexagonal prismatic refraction facets
		float HexRadius = Radius * 0.72f;
		ColorRGBA HexCol(
			std::min(1.0f, Col.r * 0.4f + 0.6f),
			std::min(1.0f, Col.g * 0.4f + 0.6f),
			std::min(1.0f, Col.b * 0.4f + 0.6f),
			Col.a * Alpha * 0.85f);
		Graphics()->SetColor(HexCol);
		const int HexSides = 6;
		const float HexStep = (2.0f * pi) / (float)HexSides;
		float HexRot = Age * 3.5f;
		for(int h = 0; h < HexSides; ++h)
		{
			float a1 = (float)h * HexStep + HexRot;
			float a2 = (float)(h + 1) * HexStep + HexRot;
			vec2 d1(std::cos(a1), std::sin(a1));
			vec2 d2(std::cos(a2), std::sin(a2));

			IGraphics::CFreeformItem HexQuad(
				Sw.m_Pos + d1 * (HexRadius - 2.0f),
				Sw.m_Pos + d2 * (HexRadius - 2.0f),
				Sw.m_Pos + d2 * (HexRadius + 2.0f),
				Sw.m_Pos + d1 * (HexRadius + 2.0f));
			Graphics()->QuadsDrawFreeform(&HexQuad, 1);
		}

		// 3. Incandescent white-hot diamond flash core
		ColorRGBA CoreCol(1.0f, 1.0f, 1.0f, Alpha * 0.95f);
		Graphics()->SetColor(CoreCol);
		float CoreSize = 8.0f * (1.0f - Progress);
		IGraphics::CFreeformItem Diamond(
			Sw.m_Pos + vec2(0.0f, -CoreSize),
			Sw.m_Pos + vec2(CoreSize, 0.0f),
			Sw.m_Pos + vec2(0.0f, CoreSize),
			Sw.m_Pos + vec2(-CoreSize, 0.0f));
		Graphics()->QuadsDrawFreeform(&Diamond, 1);

		// 4. 12 radial decelerating plasma spark jets
		for(int k = 0; k < 12; ++k)
		{
			float SparkAngle = (float)k * (pi / 6.0f) + Progress * 0.4f;
			vec2 Dir(std::cos(SparkAngle), std::sin(SparkAngle));
			vec2 SparkPos = Sw.m_Pos + Dir * (Radius * 1.18f);
			Graphics()->SetColor(HexCol);
			Graphics()->DrawCircle(SparkPos.x, SparkPos.y, 2.4f * (1.0f - Progress), 8);
		}
	}

	Graphics()->QuadsEnd();
	Graphics()->BlendNormal();
}

void CArgon::RenderSpeedometer()
{
	if(!g_Config.m_ClArgonSpeedometer)
		return;

	int LocalId = GameClient()->m_aLocalIds[g_Config.m_ClDummy];
	if(LocalId < 0 || LocalId >= MAX_CLIENTS || !GameClient()->m_Snap.m_aCharacters[LocalId].m_Active)
		return;

	vec2 Vel = GameClient()->m_aClients[LocalId].m_Predicted.m_Vel;
	float CurSpeed = length(Vel);
	float Dt = std::max(0.001f, (float)Client()->RenderFrameTime());

	m_SmoothSpeed += (CurSpeed - m_SmoothSpeed) * std::clamp(Dt * 14.0f, 0.0f, 1.0f);
	float RawAccel = (CurSpeed - m_PrevSpeed) / Dt;
	m_PrevSpeed = CurSpeed;
	m_SmoothAccel += (RawAccel - m_SmoothAccel) * std::clamp(Dt * 8.0f, 0.0f, 1.0f);

	if(m_SmoothSpeed > m_MaxRecordedSpeed)
		m_MaxRecordedSpeed = m_SmoothSpeed;

	CScreenRect SavedScreen = Graphics()->GetScreen();
	float ScreenH = 600.0f;
	float ScreenW = ScreenH * Graphics()->ScreenAspect();
	Graphics()->MapScreenToSize(ScreenW, ScreenH);

	float Scale = std::clamp((float)g_Config.m_ClArgonSpeedometerScale / 100.0f, 0.5f, 2.0f);
	float BoxW = 164.0f * Scale;
	float BoxH = 62.0f * Scale;

	vec2 BoxPos(0.0f, 0.0f);
	int PosMode = g_Config.m_ClArgonSpeedometerPos;
	if(PosMode == 1)
	{
		BoxPos = vec2(ScreenW - BoxW - 16.0f, 16.0f);
	}
	else if(PosMode == 2)
	{
		BoxPos = vec2((ScreenW - BoxW) * 0.5f, ScreenH * 0.5f + 48.0f * Scale);
	}
	else
	{
		BoxPos = vec2((ScreenW - BoxW) * 0.5f, ScreenH - BoxH - 24.0f);
	}

	ColorRGBA AccentCol = color_cast<ColorRGBA>(ColorHSLA(g_Config.m_ClArgonSpeedometerColor));

	// Background cyber card
	CUIRect Card;
	Card.x = BoxPos.x;
	Card.y = BoxPos.y;
	Card.w = BoxW;
	Card.h = BoxH;
	Card.Draw(ColorRGBA(0.02f, 0.04f, 0.08f, 0.84f), IGraphics::CORNER_ALL, 7.0f * Scale);

	// Neon cyber frame outline
	Graphics()->TextureClear();
	Graphics()->LinesBegin();
	Graphics()->SetColor(ColorRGBA(AccentCol.r, AccentCol.g, AccentCol.b, AccentCol.a * 0.45f));
	IGraphics::CLineItem Lines[4] = {
		IGraphics::CLineItem(Card.x, Card.y, Card.x + Card.w, Card.y),
		IGraphics::CLineItem(Card.x + Card.w, Card.y, Card.x + Card.w, Card.y + Card.h),
		IGraphics::CLineItem(Card.x + Card.w, Card.y + Card.h, Card.x, Card.y + Card.h),
		IGraphics::CLineItem(Card.x, Card.y + Card.h, Card.x, Card.y),
	};
	Graphics()->LinesDraw(Lines, 4);
	Graphics()->LinesEnd();

	// Render holographic circular tachometer using m_CyberHudTexture
	float DialSize = 52.0f * Scale;
	float DialX = Card.x + Card.w - DialSize - 6.0f * Scale;
	float DialY = Card.y + (Card.h - DialSize) * 0.5f;

	if(m_CyberHudTexture.IsValid())
	{
		Graphics()->BlendAdditive();
		Graphics()->TextureSet(m_CyberHudTexture);
		Graphics()->QuadsBegin();
		Graphics()->QuadsSetSubset(0.0f, 0.0f, 1.0f, 1.0f);
		Graphics()->QuadsSetRotation((float)Client()->GlobalTime() * 0.4f);
		Graphics()->SetColor(AccentCol.r, AccentCol.g, AccentCol.b, 0.85f);
		IGraphics::CQuadItem DialQuad(DialX + DialSize * 0.5f, DialY + DialSize * 0.5f, DialSize, DialSize);
		Graphics()->QuadsDraw(&DialQuad, 1);
		Graphics()->QuadsSetRotation(0.0f);
		Graphics()->QuadsEnd();
		Graphics()->BlendNormal();
	}

	// Dynamic velocity vector compass needle on the dial
	if(CurSpeed > 10.0f)
	{
		vec2 DialCenter(DialX + DialSize * 0.5f, DialY + DialSize * 0.5f);
		vec2 VelDir = normalize(Vel);
		vec2 NeedleEnd = DialCenter + VelDir * (DialSize * 0.42f);
		Graphics()->TextureClear();
		Graphics()->LinesBegin();
		Graphics()->SetColor(ColorRGBA(1.0f, 0.95f, 0.3f, 0.95f));
		IGraphics::CLineItem Needle(DialCenter.x, DialCenter.y, NeedleEnd.x, NeedleEnd.y);
		Graphics()->LinesDraw(&Needle, 1);
		Graphics()->LinesEnd();
	}

	// Telemetry Header
	CUIRect Content;
	Card.Margin(6.0f * Scale, &Content);
	TextRender()->TextColor(0.55f, 0.68f, 0.80f, 0.88f);
	char aTitle[48];
	str_format(aTitle, sizeof(aTitle), "CYBER TELEMETRY  PEAK: %d", (int)m_MaxRecordedSpeed);
	TextRender()->Text(Content.x, Content.y, 7.5f * Scale, aTitle, -1.0f);

	// Digital Speed Display
	char aSpeedStr[32];
	str_format(aSpeedStr, sizeof(aSpeedStr), "%04d", (int)m_SmoothSpeed);
	TextRender()->TextColor(AccentCol);
	float LargeFontSize = 21.0f * Scale;
	TextRender()->Text(Content.x, Content.y + 9.0f * Scale, LargeFontSize, aSpeedStr, -1.0f);

	float ValTw = TextRender()->TextWidth(LargeFontSize, aSpeedStr, -1, -1.0f);
	TextRender()->TextColor(0.70f, 0.80f, 0.90f, 0.85f);
	TextRender()->Text(Content.x + ValTw + 4.0f * Scale, Content.y + 16.0f * Scale, 8.5f * Scale, "PX/S", -1.0f);

	// Multi-segment Acceleration LED Bar
	float BarX = Content.x;
	float BarY = Content.y + 36.0f * Scale;
	float BarW = 96.0f * Scale;
	float BarH = 6.5f * Scale;

	CUIRect BarBg(BarX, BarY, BarW, BarH);
	BarBg.Draw(ColorRGBA(0.06f, 0.10f, 0.16f, 0.92f), IGraphics::CORNER_ALL, 2.0f * Scale);

	float CenterX = BarX + BarW * 0.5f;
	CUIRect CenterTick(CenterX - 1.0f, BarY - 1.0f, 2.0f, BarH + 2.0f);
	CenterTick.Draw(ColorRGBA(1.0f, 1.0f, 1.0f, 0.65f), IGraphics::CORNER_NONE, 0.0f);

	float NormalizedAccel = std::clamp(m_SmoothAccel / 1200.0f, -1.0f, 1.0f);
	if(NormalizedAccel > 0.02f)
	{
		float FillW = NormalizedAccel * (BarW * 0.5f);
		CUIRect AccelBar(CenterX, BarY, FillW, BarH);
		AccelBar.Draw(ColorRGBA(0.18f, 0.95f, 0.65f, 0.92f), IGraphics::CORNER_R, 2.0f * Scale);
	}
	else if(NormalizedAccel < -0.02f)
	{
		float FillW = -NormalizedAccel * (BarW * 0.5f);
		CUIRect DecelBar(CenterX - FillW, BarY, FillW, BarH);
		DecelBar.Draw(ColorRGBA(1.0f, 0.30f, 0.25f, 0.92f), IGraphics::CORNER_L, 2.0f * Scale);
	}

	// G-Force readout
	float GForce = (m_SmoothAccel / 800.0f);
	char aGForceStr[24];
	str_format(aGForceStr, sizeof(aGForceStr), "%+.1fG", GForce);
	TextRender()->TextColor(0.65f, 0.75f, 0.85f, 0.85f);
	TextRender()->Text(BarX + BarW + 6.0f * Scale, BarY - 1.0f * Scale, 7.5f * Scale, aGForceStr, -1.0f);

	// Hook Overdrive Boost notification
	bool Hooking = (GameClient()->m_Snap.m_aCharacters[LocalId].m_Cur.m_HookState != 0);
	if(Hooking && m_SmoothSpeed > 620.0f)
	{
		TextRender()->TextColor(0.90f, 0.35f, 1.0f, 0.98f);
		TextRender()->Text(Content.x, Content.y + 46.0f * Scale, 7.5f * Scale, ">>> HYPER HOOK BOOST <<<", -1.0f);
	}

	TextRender()->TextColor(1.0f, 1.0f, 1.0f, 1.0f);
	Graphics()->MapScreen(SavedScreen);
}

void CArgon::RenderFreezeVignette()
{
	if(!g_Config.m_ClArgonFreezeVignette)
		return;

	int LocalId = GameClient()->m_aLocalIds[g_Config.m_ClDummy];
	if(LocalId < 0 || LocalId >= MAX_CLIENTS || !GameClient()->m_Snap.m_aCharacters[LocalId].m_Active)
		return;

	bool IsFrozen = GetPlayerFreezeState(LocalId);
	float Dt = std::max(0.001f, (float)Client()->RenderFrameTime());

	float TargetAlpha = IsFrozen ? ((float)g_Config.m_ClArgonFreezeVignetteIntensity / 100.0f) : 0.0f;
	m_FreezeVignetteAlpha += (TargetAlpha - m_FreezeVignetteAlpha) * std::clamp(Dt * 7.0f, 0.0f, 1.0f);

	if(m_FreezeVignetteAlpha < 0.01f)
		return;

	bool DangerClose = false;
	float ClosestEnemyDist = 9999.0f;
	vec2 LocalPos = GameClient()->m_aClients[LocalId].m_RenderPos;
	for(int i = 0; i < MAX_CLIENTS; ++i)
	{
		if(i == LocalId || !GameClient()->m_Snap.m_aCharacters[i].m_Active)
			continue;
		if(GameClient()->m_aClients[i].m_Friend || GameClient()->m_aClients[i].m_Team == TEAM_SPECTATORS)
			continue;
		float Dist = distance(LocalPos, GameClient()->m_aClients[i].m_RenderPos);
		if(Dist < 280.0f)
		{
			DangerClose = true;
			if(Dist < ClosestEnemyDist)
				ClosestEnemyDist = Dist;
		}
	}

	CScreenRect SavedScreen = Graphics()->GetScreen();
	float ScreenH = 600.0f;
	float ScreenW = ScreenH * Graphics()->ScreenAspect();
	Graphics()->MapScreenToSize(ScreenW, ScreenH);

	float Time = (float)Client()->GlobalTime();
	float FrostPulse = std::sin(Time * 2.8f) * 0.08f;
	float TotalAlpha = std::clamp(m_FreezeVignetteAlpha + FrostPulse, 0.0f, 1.0f);

	ColorRGBA FrostColor = DangerClose ?
				       ColorRGBA(1.0f, 0.20f, 0.28f, TotalAlpha * 0.85f) :
				       ColorRGBA(0.40f, 0.82f, 1.0f, TotalAlpha * 0.75f);

	// 1. Full-screen textured crystalline frost overlay using m_FrostVignetteTexture
	if(m_FrostVignetteTexture.IsValid())
	{
		Graphics()->BlendAdditive();
		Graphics()->TextureSet(m_FrostVignetteTexture);
		Graphics()->QuadsBegin();
		Graphics()->QuadsSetSubset(0.0f, 0.0f, 1.0f, 1.0f);
		Graphics()->SetColor(FrostColor.r, FrostColor.g, FrostColor.b, TotalAlpha * 0.80f);
		IGraphics::CQuadItem FullScreenFrost(ScreenW * 0.5f, ScreenH * 0.5f, ScreenW, ScreenH);
		Graphics()->QuadsDraw(&FullScreenFrost, 1);

		// Corner reinforcement overlays for extreme cold depth
		const float CornerBox = 160.0f;
		Graphics()->SetColor(FrostColor.r, FrostColor.g, FrostColor.b, TotalAlpha * 0.65f);
		IGraphics::CQuadItem C1(CornerBox * 0.5f, CornerBox * 0.5f, CornerBox, CornerBox);
		IGraphics::CQuadItem C2(ScreenW - CornerBox * 0.5f, CornerBox * 0.5f, CornerBox, CornerBox);
		IGraphics::CQuadItem C3(CornerBox * 0.5f, ScreenH - CornerBox * 0.5f, CornerBox, CornerBox);
		IGraphics::CQuadItem C4(ScreenW - CornerBox * 0.5f, ScreenH - CornerBox * 0.5f, CornerBox, CornerBox);
		Graphics()->QuadsDraw(&C1, 1);
		Graphics()->QuadsDraw(&C2, 1);
		Graphics()->QuadsDraw(&C3, 1);
		Graphics()->QuadsDraw(&C4, 1);

		Graphics()->QuadsEnd();
		Graphics()->BlendNormal();
	}
	else
	{
		// Fallback soft border
		Graphics()->BlendAdditive();
		Graphics()->TextureClear();
		Graphics()->QuadsBegin();
		const float EdgeThick = 44.0f;
		Graphics()->SetColor(FrostColor);
		IGraphics::CFreeformItem TopQuad(vec2(0.0f, 0.0f), vec2(ScreenW, 0.0f), vec2(ScreenW, EdgeThick), vec2(0.0f, EdgeThick));
		IGraphics::CFreeformItem BotQuad(vec2(0.0f, ScreenH - EdgeThick), vec2(ScreenW, ScreenH - EdgeThick), vec2(ScreenW, ScreenH), vec2(0.0f, ScreenH));
		Graphics()->QuadsDrawFreeform(&TopQuad, 1);
		Graphics()->QuadsDrawFreeform(&BotQuad, 1);
		Graphics()->QuadsEnd();
		Graphics()->BlendNormal();
	}

	// 2. Animated tactical danger warning HUD when hostiles are close
	if(DangerClose)
	{
		float WarningPulse = std::sin(Time * 8.0f) * 0.5f + 0.5f;
		ColorRGBA DangerCol(1.0f, 0.15f, 0.22f, (0.75f + WarningPulse * 0.25f) * TotalAlpha);

		// High-tech corner bracket reticles
		const float BracketW = 38.0f;
		const float BracketH = 38.0f;
		const float BMargin = 20.0f;

		Graphics()->TextureClear();
		Graphics()->LinesBegin();
		Graphics()->SetColor(DangerCol);
		IGraphics::CLineItem ReticleLines[8] = {
			// Top-Left
			IGraphics::CLineItem(BMargin, BMargin, BMargin + BracketW, BMargin),
			IGraphics::CLineItem(BMargin, BMargin, BMargin, BMargin + BracketH),
			// Top-Right
			IGraphics::CLineItem(ScreenW - BMargin, BMargin, ScreenW - BMargin - BracketW, BMargin),
			IGraphics::CLineItem(ScreenW - BMargin, BMargin, ScreenW - BMargin, BMargin + BracketH),
			// Bottom-Left
			IGraphics::CLineItem(BMargin, ScreenH - BMargin, BMargin + BracketW, ScreenH - BMargin),
			IGraphics::CLineItem(BMargin, ScreenH - BMargin, BMargin, ScreenH - BMargin - BracketH),
			// Bottom-Right
			IGraphics::CLineItem(ScreenW - BMargin, ScreenH - BMargin, ScreenW - BMargin - BracketW, ScreenH - BMargin),
			IGraphics::CLineItem(ScreenW - BMargin, ScreenH - BMargin, ScreenW - BMargin, ScreenH - BMargin - BracketH),
		};
		Graphics()->LinesDraw(ReticleLines, 8);
		Graphics()->LinesEnd();

		// Warning text banner
		char aWarnMsg[64];
		str_format(aWarnMsg, sizeof(aWarnMsg), "! HOSTILE LOCK WARNING [%.1fm] !", ClosestEnemyDist / 32.0f);
		float FontSize = 12.0f;
		float Tw = TextRender()->TextWidth(FontSize, aWarnMsg, -1, -1.0f);
		float BannerX = (ScreenW - Tw) * 0.5f;
		float BannerY = 28.0f;

		CUIRect WarnBg(BannerX - 8.0f, BannerY - 3.0f, Tw + 16.0f, FontSize + 6.0f);
		WarnBg.Draw(ColorRGBA(0.08f, 0.01f, 0.02f, 0.85f * TotalAlpha), IGraphics::CORNER_ALL, 4.0f);

		TextRender()->TextColor(1.0f, 0.25f, 0.30f, DangerCol.a);
		TextRender()->Text(BannerX, BannerY, FontSize, aWarnMsg, -1.0f);
		TextRender()->TextColor(1.0f, 1.0f, 1.0f, 1.0f);
	}

	Graphics()->MapScreen(SavedScreen);
}
