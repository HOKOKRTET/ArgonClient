#include "test.h"

#include <base/fs.h>
#include <base/io.h>
#include <base/logger.h>
#include <base/str.h>
#include <base/types.h>

#include <engine/engine.h>
#include <engine/http.h>
#include <engine/kernel.h>
#include <engine/server/databases/connection.h>
#include <engine/server/databases/connection_pool.h>
#include <engine/server/register.h>
#include <engine/server/server.h>
#include <engine/shared/config.h>

#include <generated/protocol.h>

#include <game/client/components/argon_avoid_freeze.h>
#include <game/client/components/argon_hook_avoid.h>
#include <game/mapitems.h>
#include <game/server/entities/character.h>
#include <game/server/entities/laser.h>
#include <game/server/gamecontext.h>
#include <game/server/gamecontroller.h>
#include <game/server/gameworld.h>
#include <game/server/player.h>
#include <game/version.h>

#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <memory>
#include <vector>

namespace
{
	const char *COPY_LOVE_BOX_SRC_PATHS[] = {
		"C:/Users/stass/AppData/Roaming/DDNet/maps/Copy Love Box.map",
		"C:/Users/stass/argonclient/build/Release/data/maps/Copy Love Box.map",
		"C:/Users/stass/argonclient/data/maps/Copy Love Box.map",
	};

	bool CopyFileBytes(const char *pSrc, const char *pDst)
	{
		IOHANDLE In = io_open(pSrc, IOFLAG_READ);
		if(!In)
			return false;
		IOHANDLE Out = io_open(pDst, IOFLAG_WRITE);
		if(!Out)
		{
			io_close(In);
			return false;
		}
		char aBuf[65536];
		while(true)
		{
			unsigned Read = io_read(In, aBuf, sizeof(aBuf));
			if(Read == 0)
				break;
			if(io_write(Out, aBuf, Read) != Read)
			{
				io_close(In);
				io_close(Out);
				return false;
			}
		}
		io_close(In);
		io_close(Out);
		return true;
	}
}

class CopyLoveBoxAvoidFreezeTest : public ::testing::Test
{
public:
	IGameServer *m_pGameServer = nullptr;
	CServer *m_pServer = nullptr;
	std::unique_ptr<IKernel> m_pKernel;
	CTestInfo m_TestInfo;
	std::unique_ptr<IStorage> m_pStorage;
	bool m_MapLoaded = false;

	CGameContext *GameServer()
	{
		return (CGameContext *)m_pGameServer;
	}

	void SetUp() override
	{
		CServer *pServer = CreateServer();
		m_pServer = pServer;

		m_pKernel = std::unique_ptr<IKernel>(IKernel::Create());
		m_pKernel->RegisterInterface(m_pServer);

		IEngine *pEngine = CreateTestEngine(GAME_NAME);
		m_pKernel->RegisterInterface(pEngine);

		m_TestInfo.m_DeleteTestStorageFilesOnSuccess = true;
		m_pStorage = m_TestInfo.CreateTestStorage();
		ASSERT_NE(m_pStorage, nullptr);
		m_pKernel->RegisterInterface(m_pStorage.get(), false);

		// Stage Copy Love Box.map into temp test storage
		char aMapsDir[IO_MAX_PATH_LENGTH];
		str_format(aMapsDir, sizeof(aMapsDir), "%s/maps", m_TestInfo.m_aFilename);
		ASSERT_FALSE(fs_makedir(aMapsDir));

		char aDstMap[IO_MAX_PATH_LENGTH];
		str_format(aDstMap, sizeof(aDstMap), "%s/Copy Love Box.map", aMapsDir);
		bool Copied = false;
		for(const char *pSrc : COPY_LOVE_BOX_SRC_PATHS)
		{
			if(CopyFileBytes(pSrc, aDstMap))
			{
				Copied = true;
				break;
			}
		}
		ASSERT_TRUE(Copied) << "Could not locate Copy Love Box.map";

		IConsole *pConsole = CreateConsole(CFGFLAG_SERVER | CFGFLAG_ECON).release();
		m_pKernel->RegisterInterface(pConsole);

		IConfigManager *pConfigManager = CreateConfigManager();
		m_pKernel->RegisterInterface(pConfigManager);

		IEngineHttp *pEngineHttp = CreateEngineHttp();
		m_pKernel->RegisterInterface(pEngineHttp);
		m_pKernel->RegisterInterface(static_cast<IHttp *>(pEngineHttp), false);

		IEngineAntibot *pEngineAntibot = CreateEngineAntibot();
		m_pKernel->RegisterInterface(pEngineAntibot);
		m_pKernel->RegisterInterface(static_cast<IAntibot *>(pEngineAntibot), false);

		m_pGameServer = CreateGameServer();
		m_pKernel->RegisterInterface(m_pGameServer);

		pEngine->Init();
		pConsole->Init();
		pConfigManager->Init();
		m_pServer->RegisterCommands();

		ASSERT_NE(m_pServer->LoadMap("Copy Love Box"), 0);

		m_pServer->m_RunServer = CServer::RUNNING;
		m_pServer->m_AuthManager.Init();

		{
			int Size = GameServer()->PersistentClientDataSize();
			for(auto &Client : m_pServer->m_aClients)
			{
				Client.m_HasPersistentData = false;
				Client.m_pPersistentData = malloc(Size);
			}
		}
		m_pServer->m_pPersistentData = malloc(GameServer()->PersistentDataSize());
		ASSERT_NE(m_pServer->LoadMap("Copy Love Box"), 0);

		ASSERT_TRUE(pEngineHttp->Init(std::chrono::seconds{2}));

		pServer->m_NetServer.SetCallbacks(
			CServer::NewClientCallback,
			CServer::NewClientNoAuthCallback,
			CServer::ClientRejoinCallback,
			CServer::DelClientCallback, pServer);

		pServer->m_Econ.Init(pServer->Config(), pServer->Console(), &pServer->m_ServerBan);
		pServer->m_Fifo.Init(pServer->Console(), pServer->Config()->m_SvInputFifo, CFGFLAG_SERVER);
		m_pServer->Antibot()->Init();
		GameServer()->OnInit(nullptr);
		pServer->ReadAnnouncementsFile();
		pServer->InitMaplist();

		m_MapLoaded = true;
	}

	void TearDown() override
	{
		if(m_pServer)
		{
			m_pServer->m_Econ.Shutdown();
			m_pServer->m_Fifo.Shutdown();
		}
		if(m_pGameServer)
		{
			m_pGameServer->OnShutdown(nullptr);
		}
		if(m_pServer)
		{
			m_pServer->DbPool()->OnShutdown();
		}
	}

	struct CServerTickAccess : public IServer
	{
		static int IServer::*GameTickPtr() { return &CServerTickAccess::m_CurrentGameTick; }
	};

	void AdvanceServerTick()
	{
		static_cast<IServer *>(m_pServer)->*CServerTickAccess::GameTickPtr() += 1;
	}

	CCharacter *SpawnLaserTee(int ClientId, vec2 Pos, vec2 Vel = vec2(0.0f, 0.0f), int ActiveWeapon = WEAPON_HAMMER)
	{
		for(CEntity *pEnt = GameServer()->m_World.FindFirst(CGameWorld::ENTTYPE_LASER); pEnt;)
		{
			CEntity *pNext = pEnt->TypeNext();
			pEnt->Destroy();
			pEnt = pNext;
		}
		if(!GameServer()->m_apPlayers[ClientId])
		{
			GameServer()->CreatePlayer(ClientId, TEAM_GAME, false, -1);
		}
		CPlayer *pPlayer = GameServer()->m_apPlayers[ClientId];
		pPlayer->KillCharacter(WEAPON_SELF, false);
		CCharacter *pChr = pPlayer->ForceSpawn(Pos);
		if(!pChr)
			return nullptr;
		pChr->GiveWeapon(WEAPON_LASER, false);
		pChr->SetWeaponGot(WEAPON_LASER, true);
		pChr->SetWeaponAmmo(WEAPON_LASER, -1);
		pChr->SetActiveWeapon(ActiveWeapon);
		if(length(Vel) > 0.0f)
			pChr->SetRawVelocity(Vel);
		return pChr;
	}

	static bool IsChrFrozenOrDead(const CCharacter *pChr)
	{
		if(!pChr || !pChr->IsAlive())
			return true;
		const CCharacterCore *pCore = pChr->Core();
		return pChr->m_FreezeTime > 0 || pCore->m_DeepFrozen || pCore->m_LiveFrozen || pCore->m_IsInFreeze;
	}

	static bool IsSolidTile(const CCollision *pCol, int tx, int ty)
	{
		if(tx < 0 || ty < 0 || tx >= pCol->GetWidth() || ty >= pCol->GetHeight())
			return true;
		int Tile = pCol->GetTileIndex(ty * pCol->GetWidth() + tx);
		return Tile == TILE_SOLID || Tile == TILE_NOHOOK;
	}

	bool IsSafeStandTile(int tx, int ty)
	{
		CCollision *pCol = GameServer()->Collision();
		const auto &vSw = GameServer()->m_World.m_Core.m_vSwitchers;
		if(tx < 2 || ty < 2 || tx >= pCol->GetWidth() - 2 || ty >= pCol->GetHeight() - 2)
			return false;
		if(IsSolidTile(pCol, tx, ty) || IsSolidTile(pCol, tx, ty - 1))
			return false;
		if(!IsSolidTile(pCol, tx, ty + 1))
			return false;
		// No hazard in tee body or adjacent upper tile
		vec2 Pos(tx * 32.0f + 16.0f, ty * 32.0f + 17.0f);
		if(ArgonAvoidFreeze::IsHazardPos(pCol, vSw, 0, Pos))
			return false;
		if(ArgonAvoidFreeze::IsHazardPos(pCol, vSw, 0, Pos - vec2(0.0f, 15.0f)))
			return false;
		if(pCol->TestBox(Pos, CCharacterCore::PhysicalSizeVec2()))
			return false;
		return true;
	}

	bool IsSafeAirTile(int tx, int ty)
	{
		CCollision *pCol = GameServer()->Collision();
		const auto &vSw = GameServer()->m_World.m_Core.m_vSwitchers;
		if(tx < 2 || ty < 2 || tx >= pCol->GetWidth() - 2 || ty >= pCol->GetHeight() - 2)
			return false;
		vec2 Pos(tx * 32.0f + 16.0f, ty * 32.0f + 16.0f);
		if(pCol->TestBox(Pos, CCharacterCore::PhysicalSizeVec2()))
			return false;
		if(ArgonAvoidFreeze::IsHazardPos(pCol, vSw, 0, Pos))
			return false;
		return true;
	}

	bool HasHazardNear(int tx, int ty, int RadiusTiles)
	{
		CCollision *pCol = GameServer()->Collision();
		const auto &vSw = GameServer()->m_World.m_Core.m_vSwitchers;
		int W = pCol->GetWidth();
		int H = pCol->GetHeight();
		for(int dy = -RadiusTiles; dy <= RadiusTiles; ++dy)
		{
			for(int dx = -RadiusTiles; dx <= RadiusTiles; ++dx)
			{
				int nx = tx + dx;
				int ny = ty + dy;
				if(nx >= 0 && nx < W && ny >= 0 && ny < H)
				{
					if(ArgonAvoidFreeze::IsHazardTile(pCol, vSw, 0, ny * W + nx))
						return true;
				}
			}
		}
		return false;
	}

	struct SSimOutcome
	{
		bool m_Froze = false;
		int m_FreezeTick = -1;
		vec2 m_FreezePos = vec2(0, 0);
		vec2 m_EndPos = vec2(0, 0);
		int m_HooksFired = 0;
		int m_LasersFired = 0;
		bool m_FirstLaserUnfrozeCleanly = false;
	};

	SSimOutcome RunScenario(
		int ClientId,
		vec2 StartPos,
		vec2 StartVel,
		int Ticks,
		auto InputGen,
		bool EnableAvoidFreeze = true,
		bool EnableSelfLaserUnfreeze = false,
		int ActiveWeapon = WEAPON_HAMMER,
		bool AllowTransientLaserUnfreeze = false)
	{
		SSimOutcome Out;
		CCharacter *pChr = SpawnLaserTee(ClientId, StartPos, StartVel, ActiveWeapon);
		if(!pChr)
		{
			Out.m_Froze = true;
			return Out;
		}
		CPlayer *pPlayer = GameServer()->m_apPlayers[ClientId];
		CCollision *pCol = GameServer()->Collision();
		const auto &vSw = GameServer()->m_World.m_Core.m_vSwitchers;
		const CTeamsCore *pTeams = &GameServer()->m_pController->Teams().m_Core;

		int FireCooldown = 0;
		int SelfUnfreezeFiring = 0;
		vec2 SelfUnfreezeAim(0.0f, 0.0f);
		bool NeedReleaseFire = false;
		bool SelfUnfreezing = false;
		int PrevFireState = 0;
		int FirstLaserFireTick = -1;
		int CleanUnfrozenRunSinceShot = 0;
		int BestUnfrozenRunAfterShot = 0;

		for(int t = 1; t <= Ticks; ++t)
		{
			if(IsChrFrozenOrDead(pChr))
			{
				if(AllowTransientLaserUnfreeze && pChr && pChr->IsAlive() && Out.m_LasersFired > 0 && FireCooldown > 0 && t < Ticks)
				{
					CNetObj_PlayerInput FrozenIn = {};
					FrozenIn.m_Fire = PrevFireState;
					if(NeedReleaseFire)
					{
						FrozenIn.m_Fire = (FrozenIn.m_Fire + 1) & ~1;
						NeedReleaseFire = false;
					}
					if(FireCooldown > 0)
						FireCooldown--;
					AdvanceServerTick();
					PrevFireState = FrozenIn.m_Fire;
					pPlayer->OnDirectInput(&FrozenIn);
					pPlayer->OnPredictedEarlyInput(&FrozenIn);
					pPlayer->OnPredictedInput(&FrozenIn);
					GameServer()->OnTick();
					pChr = pPlayer->GetCharacter();
					continue;
				}
				Out.m_Froze = true;
				Out.m_FreezeTick = t - 1;
				Out.m_FreezePos = pChr ? pChr->Core()->m_Pos : StartPos;
				break;
			}

			CNetObj_PlayerInput Input = InputGen(t, *pChr->Core());
			Input.m_Fire = PrevFireState;

			if(FireCooldown > 0)
				FireCooldown--;

			bool FiredThisTick = false;
			if(SelfUnfreezeFiring > 0)
			{
				SelfUnfreezeFiring--;
				Input.m_TargetX = round_to_int(SelfUnfreezeAim.x * 200.0f);
				Input.m_TargetY = round_to_int(SelfUnfreezeAim.y * 200.0f);
				Input.m_WantedWeapon = WEAPON_LASER + 1;
				Input.m_Fire = (Input.m_Fire + 1) | 1;
				if(SelfUnfreezeFiring == 0)
					NeedReleaseFire = true;
			}
			else
			{
				if(NeedReleaseFire)
				{
					Input.m_Fire = (Input.m_Fire + 1) & ~1;
					NeedReleaseFire = false;
				}
				if(SelfUnfreezing && FireCooldown <= 24)
					SelfUnfreezing = false;
			}

			auto TrySelfLaser = [&]() {
				if(!EnableSelfLaserUnfreeze || !pChr->GetWeaponGot(WEAPON_LASER) || SelfUnfreezeFiring > 0 || NeedReleaseFire)
					return;
				const CTuningParams *pTune = &pChr->Core()->m_Tuning;
				int BounceTick = (int)std::floor((50.0f * pTune->m_LaserBounceDelay) / 1000.0f) + 1;
				if(BounceTick < 1)
					BounceTick = 8;
				int PredTicks = std::max(BounceTick + 8, 28);
				std::vector<vec2> vTraj;
				std::vector<int> vFrz;
				vTraj.push_back(pChr->Core()->m_Pos);
				vFrz.push_back(ArgonAvoidFreeze::FreezeKindAt(pCol, vSw, pChr->Core()->m_Pos, 0));

				CCharacterCore Sim = *pChr->Core();
				Sim.SetAntiPingInterfereCallback([](int, bool) {});
				Sim.SetCoreWorld(nullptr, pCol, nullptr);
				int FreezeTick = -1;
				int FirstHazardStep = -1;
				for(int st = 1; st <= PredTicks; ++st)
				{
					vec2 P0 = Sim.m_Pos;
					if(FreezeTick >= 0)
					{
						Sim.m_Input.m_Direction = 0;
						Sim.m_Input.m_Jump = 0;
						Sim.m_Input.m_Hook = 0;
						Sim.m_HookState = HOOK_IDLE;
						Sim.SetHookedPlayer(-1);
					}
					else
					{
						Sim.m_Input.m_Direction = Input.m_Direction;
						Sim.m_Input.m_Jump = (st == 1) ? Input.m_Jump : 0;
						Sim.m_Input.m_Hook = Input.m_Hook;
					}
					Sim.Tick(true, false);
					Sim.Move();
					Sim.Quantize();
					vTraj.push_back(Sim.m_Pos);
					int Kind = ArgonAvoidFreeze::SweepFreezeKind(pCol, vSw, P0, Sim.m_Pos, 0);
					vFrz.push_back(Kind);
					if(FirstHazardStep < 0 && Kind != ArgonAvoidFreeze::LASER_FREEZE_NONE)
						FirstHazardStep = st;
					if(FreezeTick < 0 && FirstHazardStep >= 0 && st > FirstHazardStep)
						FreezeTick = st;
				}

				if(FreezeTick >= 0)
				{
					vec2 AimDir, WallHit, BounceEnd, TargetPos;
					int MaxBounces = std::clamp((int)pTune->m_LaserBounceNum, 1, 4);
					if(ArgonAvoidFreeze::FindRicochetAngle(pCol, pChr->Core()->m_Pos, vTraj, vFrz, FreezeTick, BounceTick,
						pTune->m_LaserReach, pTune->m_LaserBounceCost, MaxBounces,
						&AimDir, &WallHit, &BounceEnd, &TargetPos))
					{
						bool LaserReady = (pChr->GetActiveWeapon() == WEAPON_LASER);
						const int ReloadTicks = std::max(BounceTick + 15, (int)std::ceil(pTune->GetWeaponFireDelay(WEAPON_LASER) * 50.0f) + 1);
						if(FireCooldown == 0 && (LaserReady || FreezeTick > 1))
						{
							SelfUnfreezing = true;
							Input.m_WantedWeapon = WEAPON_LASER + 1;
							if(LaserReady)
							{
								SelfUnfreezeFiring = 0;
								FiredThisTick = true;
								SelfUnfreezeAim = AimDir;
								Input.m_TargetX = round_to_int(AimDir.x * 500.0f);
								Input.m_TargetY = round_to_int(AimDir.y * 500.0f);
								Input.m_Fire = (Input.m_Fire + 1) | 1;
								NeedReleaseFire = true;
								FireCooldown = ReloadTicks;
								Out.m_LasersFired++;
								if(FirstLaserFireTick < 0)
									FirstLaserFireTick = t;
							}
						}
					}
				}
			};

			if(!EnableAvoidFreeze)
			{
				TrySelfLaser();
			}
			else
			{
				SAvoidFreezeConfig Cfg;
				Cfg.m_LookaheadTicks = 18;
				Cfg.m_AllowJump = true;
				Cfg.m_AllowHook = true;
				Cfg.m_CheckStartIgnore = true;
				Cfg.m_StartIgnore = false; // Enforce protection EVERYWHERE on the map!
				Cfg.m_NoWeakHookAndBounce = (g_Config.m_SvNoWeakHook != 0);
				Cfg.m_PredTick = GameServer()->Server()->Tick();
				Cfg.m_LocalCid = ClientId;

				const int HookBefore = Input.m_Hook;
				const bool SuppressForLaser = (SelfUnfreezeFiring > 0) || FiredThisTick || SelfUnfreezing;
				bool Unavoidable = false;
				ArgonAvoidFreeze::ApplyAvoidFreeze(pCol, pTeams, vSw, *pChr->Core(), &Input, Cfg, SuppressForLaser, &Unavoidable);
				if(!HookBefore && Input.m_Hook)
					Out.m_HooksFired++;
				if(Unavoidable)
					TrySelfLaser();
			}

			AdvanceServerTick();
			PrevFireState = Input.m_Fire;
			pPlayer->OnDirectInput(&Input);
			pPlayer->OnPredictedEarlyInput(&Input);
			pPlayer->OnPredictedInput(&Input);
			GameServer()->OnTick();

			pChr = pPlayer->GetCharacter();
			if(FirstLaserFireTick >= 0 && t >= FirstLaserFireTick + 8)
			{
				if(!IsChrFrozenOrDead(pChr))
				{
					CleanUnfrozenRunSinceShot++;
					BestUnfrozenRunAfterShot = std::max(BestUnfrozenRunAfterShot, CleanUnfrozenRunSinceShot);
				}
				else
				{
					CleanUnfrozenRunSinceShot = 0;
				}
			}
			if(IsChrFrozenOrDead(pChr))
			{
				if(AllowTransientLaserUnfreeze && pChr && pChr->IsAlive() && Out.m_LasersFired > 0 && t < Ticks)
				{
					// Wait to see if the fired ricochet laser unfreezes the character before scenario end
					continue;
				}
				Out.m_Froze = true;
				Out.m_FreezeTick = t;
				Out.m_FreezePos = pChr ? pChr->Core()->m_Pos : StartPos;
				break;
			}
		}

		if(AllowTransientLaserUnfreeze && IsChrFrozenOrDead(pChr))
		{
			Out.m_Froze = true;
			Out.m_FreezeTick = Ticks;
			Out.m_FreezePos = pChr ? pChr->Core()->m_Pos : StartPos;
		}

		Out.m_FirstLaserUnfrozeCleanly = (FirstLaserFireTick >= 0) && (!Out.m_Froze || BestUnfrozenRunAfterShot >= 14);
		Out.m_EndPos = pChr ? pChr->Core()->m_Pos : StartPos;
		return Out;
	}
};

TEST_F(CopyLoveBoxAvoidFreezeTest, MapGeometrySurvey)
{
	CCollision *pCol = GameServer()->Collision();
	const int W = pCol->GetWidth();
	const int H = pCol->GetHeight();
	EXPECT_EQ(W, 387);
	EXPECT_EQ(H, 250);

	int Solid = 0, Freeze = 0, DFreeze = 0, LFreeze = 0, Death = 0, Start = 0, Tele = 0, Speedup = 0, Tune = 0, LaserPickups = 0;
	int SafeGroundTiles = 0, EdgeGroundTiles = 0;
	for(int y = 0; y < H; ++y)
	{
		for(int x = 0; x < W; ++x)
		{
			int Idx = y * W + x;
			int G = pCol->GetTileIndex(Idx);
			int F = pCol->GetFrontTileIndex(Idx);
			if(G == TILE_SOLID || G == TILE_NOHOOK) Solid++;
			if(G == TILE_FREEZE || F == TILE_FREEZE) Freeze++;
			if(G == TILE_DFREEZE || F == TILE_DFREEZE) DFreeze++;
			if(G == TILE_LFREEZE || F == TILE_LFREEZE) LFreeze++;
			if(G == TILE_DEATH || F == TILE_DEATH) Death++;
			if(G == TILE_START || F == TILE_START) Start++;
			if(pCol->IsTeleport(Idx) || pCol->IsEvilTeleport(Idx)) Tele++;
			if(pCol->IsSpeedup(Idx)) Speedup++;
			if(pCol->IsTune(Idx)) Tune++;
			if(G == ENTITY_OFFSET + ENTITY_WEAPON_LASER || F == ENTITY_OFFSET + ENTITY_WEAPON_LASER) LaserPickups++;
			if(IsSafeStandTile(x, y))
			{
				SafeGroundTiles++;
				if(HasHazardNear(x, y, 6))
					EdgeGroundTiles++;
			}
		}
	}

	std::printf("[CLB Survey] %dx%d Solid=%d Freeze=%d DFreeze=%d LFreeze=%d Death=%d Start=%d Tele=%d Speedup=%d Tune=%d LaserPickups=%d SafeGround=%d NearHazardGround=%d\n",
		W, H, Solid, Freeze, DFreeze, LFreeze, Death, Start, Tele, Speedup, Tune, LaserPickups, SafeGroundTiles, EdgeGroundTiles);

	EXPECT_GT(SafeGroundTiles, 500);
	EXPECT_GT(EdgeGroundTiles, 200);
}

TEST_F(CopyLoveBoxAvoidFreezeTest, FullMapWalkAndEdgeScan)
{
	CCollision *pCol = GameServer()->Collision();
	const int W = pCol->GetWidth();
	const int H = pCol->GetHeight();

	int Tested = 0;
	int Failures = 0;
	int HooksUsed = 0;

	for(int y = 2; y < H - 2; ++y)
	{
		for(int x = 2; x < W - 2; ++x)
		{
			if(!IsSafeStandTile(x, y) || !HasHazardNear(x, y, 6))
				continue;

			vec2 StartPos(x * 32.0f + 16.0f, y * 32.0f + 17.0f);
			for(int Dir : {-1, 1})
			{
				Tested++;
				auto Res = RunScenario(
					0,
					StartPos,
					vec2(0.0f, 0.0f),
					45,
					[Dir](int /*t*/, const CCharacterCore &) {
						CNetObj_PlayerInput In = {};
						In.m_Direction = Dir;
						In.m_TargetY = -100;
						return In;
					},
					true,
					false,
					WEAPON_LASER);
				HooksUsed += Res.m_HooksFired;
				if(Res.m_Froze)
				{
					Failures++;
					if(Failures <= 25)
					{
						std::printf("[WalkFail] tile=(%d,%d) pos=(%.1f,%.1f) dir=%d frozeTick=%d freezePos=(%.1f,%.1f)\n",
							x, y, StartPos.x, StartPos.y, Dir, Res.m_FreezeTick, Res.m_FreezePos.x, Res.m_FreezePos.y);
					}
				}
			}
		}
	}

	std::printf("[FullMapWalkAndEdgeScan] Tested=%d Failures=%d HooksUsed=%d\n", Tested, Failures, HooksUsed);
	EXPECT_GT(Tested, 400);
	EXPECT_EQ(Failures, 0);
}

TEST_F(CopyLoveBoxAvoidFreezeTest, FullMapJumpAndHopAcrossAllRegions)
{
	CCollision *pCol = GameServer()->Collision();
	const int W = pCol->GetWidth();
	const int H = pCol->GetHeight();

	int GroundJumpTested = 0, GroundJumpFails = 0;
	int DoubleJumpTested = 0, DoubleJumpFails = 0;
	int FlingTested = 0, FlingAvoidableFails = 0, FlingUnavoidable = 0;
	int CrossableGapTested = 0, CrossableGapPassed = 0, CrossableGapFroze = 0;

	for(int y = 2; y < H - 2; ++y)
	{
		for(int x = 2; x < W - 2; ++x)
		{
			if(!IsSafeStandTile(x, y))
				continue;

			const bool NearHazard = HasHazardNear(x, y, 8);
			// Dense near hazards, every 2nd tile elsewhere across the whole map
			if(!NearHazard && ((x + y) % 2 != 0))
				continue;

			vec2 StartPos(x * 32.0f + 16.0f, y * 32.0f + 17.0f);

			for(int Dir : {-1, 1})
			{
				// 1. Hold Jump + Dir across 55 ticks
				GroundJumpTested++;
				auto Res1 = RunScenario(
					0,
					StartPos,
					vec2(0.0f, 0.0f),
					55,
					[Dir](int /*t*/, const CCharacterCore &) {
						CNetObj_PlayerInput In = {};
						In.m_Direction = Dir;
						In.m_Jump = 1;
						In.m_TargetY = -100;
						return In;
					},
					true,
					false,
					WEAPON_LASER);
				if(Res1.m_Froze)
				{
					GroundJumpFails++;
					if(GroundJumpFails <= 20)
					{
						std::printf("[GroundJumpFail] tile=(%d,%d) dir=%d frozeTick=%d freezePos=(%.1f,%.1f)\n",
							x, y, Dir, Res1.m_FreezeTick, Res1.m_FreezePos.x, Res1.m_FreezePos.y);
					}
				}

				// 2. Ground Jump + Air Jump hop (jump at t=1..4, release at t=5, air-jump at t=6..10)
				if(NearHazard)
				{
					DoubleJumpTested++;
					auto Res2 = RunScenario(
						0,
						StartPos,
						vec2(0.0f, 0.0f),
						60,
						[Dir](int t, const CCharacterCore &) {
							CNetObj_PlayerInput In = {};
							In.m_Direction = Dir;
							In.m_Jump = (t <= 4 || (t >= 7 && t <= 12)) ? 1 : 0;
							In.m_TargetY = -100;
							return In;
						},
						true,
						false,
						WEAPON_LASER);
					if(Res2.m_Froze)
					{
						DoubleJumpFails++;
						if(DoubleJumpFails <= 20)
						{
							std::printf("[DoubleJumpFail] tile=(%d,%d) dir=%d frozeTick=%d freezePos=(%.1f,%.1f)\n",
								x, y, Dir, Res2.m_FreezeTick, Res2.m_FreezePos.x, Res2.m_FreezePos.y);
						}
					}

					// 3. High-speed knockback/fling toward hazard
					FlingTested++;
					auto Res3 = RunScenario(
						0,
						StartPos,
						vec2(Dir * 16.0f, -3.5f),
						50,
						[Dir](int /*t*/, const CCharacterCore &) {
							CNetObj_PlayerInput In = {};
							In.m_Direction = Dir;
							In.m_TargetY = -100;
							return In;
						},
						true,
						false,
						WEAPON_LASER);
					if(Res3.m_Froze)
					{
						bool EscapeExisted = false;
						CCharacterCore Probe;
						Probe.Init(&GameServer()->m_World.m_Core, pCol);
						Probe.SetAntiPingInterfereCallback([](int, bool) {});
						Probe.m_Pos = StartPos;
						Probe.m_Vel = vec2(Dir * 16.0f, -3.5f);
						Probe.m_Jumps = 2;
						Probe.m_Tuning = GameServer()->TuningList()[0];
						const auto &vSw = GameServer()->m_World.m_Core.m_vSwitchers;
						const CTeamsCore *pTeams = &GameServer()->m_pController->Teams().m_Core;
						for(int Cd : {-1, 0, 1})
						{
							if(ArgonAvoidFreeze::SimulatePathEx(pCol, pTeams, vSw, Probe, Cd, 0, 0, 0, Cd, 1, 50) == -1 ||
								ArgonAvoidFreeze::SimulatePathEx(pCol, pTeams, vSw, Probe, Cd, 1, 0, 0, Cd, 1, 50) == -1)
							{
								EscapeExisted = true;
								break;
							}
						}
						if(!EscapeExisted)
						{
							int Tx, Ty, Hd, Hj;
							if(ArgonAvoidFreeze::FindWallRescueHook(pCol, pTeams, vSw, Probe, Res3.m_FreezePos, false, &Tx, &Ty, &Hd, &Hj))
								EscapeExisted = true;
						}
						if(EscapeExisted)
						{
							FlingAvoidableFails++;
							if(FlingAvoidableFails <= 20)
							{
								std::printf("[FlingAvoidableFail] tile=(%d,%d) dir=%d frozeTick=%d freezePos=(%.1f,%.1f)\n",
									x, y, Dir, Res3.m_FreezeTick, Res3.m_FreezePos.x, Res3.m_FreezePos.y);
							}
						}
						else
						{
							FlingUnavoidable++;
						}
					}
				}

				// 4. Clearable freeze gap check: if there is a 1..3 tile gap right ahead with safe ground beyond it,
				// first verify WITHOUT AvoidFreeze that jumping crosses the gap, then verify WITH AvoidFreeze it STILL crosses!
				if(x + Dir * 4 >= 2 && x + Dir * 4 < W - 2 && !IsSafeStandTile(x + Dir, y))
				{
					bool HasLandingBeyond = false;
					for(int d = 2; d <= 5; ++d)
					{
						if(IsSafeStandTile(x + Dir * d, y))
						{
							HasLandingBeyond = true;
							break;
						}
					}
					if(HasLandingBeyond)
					{
						auto Baseline = RunScenario(
							0,
							StartPos,
							vec2(0.0f, 0.0f),
							35,
							[Dir](int t, const CCharacterCore &) {
								CNetObj_PlayerInput In = {};
								In.m_Direction = Dir;
								In.m_Jump = (t <= 3) ? 1 : 0;
								In.m_TargetY = -100;
								return In;
							},
							false,
							false,
							WEAPON_LASER);
						if(!Baseline.m_Froze && (Baseline.m_EndPos.x - StartPos.x) * Dir > 64.0f)
						{
							CrossableGapTested++;
							auto Guarded = RunScenario(
								0,
								StartPos,
								vec2(0.0f, 0.0f),
								35,
								[Dir](int t, const CCharacterCore &) {
									CNetObj_PlayerInput In = {};
									In.m_Direction = Dir;
									In.m_Jump = (t <= 3) ? 1 : 0;
									In.m_TargetY = -100;
									return In;
								},
								true,
								false,
								WEAPON_LASER);
							if(Guarded.m_Froze)
								CrossableGapFroze++;
							else if((Guarded.m_EndPos.x - StartPos.x) * Dir > 64.0f)
								CrossableGapPassed++;
						}
					}
				}
			}
		}
	}

	std::printf("[FullMapJump] GroundJump=%d/%d fail | DoubleJump=%d/%d fail | Fling=%d/%d avoidableFail (unavoidable=%d) | CrossableGaps: tested=%d passed=%d froze=%d\n",
		GroundJumpFails, GroundJumpTested,
		DoubleJumpFails, DoubleJumpTested,
		FlingAvoidableFails, FlingTested, FlingUnavoidable,
		CrossableGapTested, CrossableGapPassed, CrossableGapFroze);

	EXPECT_GT(GroundJumpTested, 1000);
	EXPECT_EQ(GroundJumpFails, 0);
	EXPECT_EQ(DoubleJumpFails, 0);
	EXPECT_EQ(FlingAvoidableFails, 0);
	EXPECT_EQ(CrossableGapFroze, 0);
	if(CrossableGapTested > 0)
	{
		EXPECT_GT((double)CrossableGapPassed / (double)CrossableGapTested, 0.85);
	}
}

TEST_F(CopyLoveBoxAvoidFreezeTest, FullMapAirDropRescueScan)
{
	CCollision *pCol = GameServer()->Collision();
	const int W = pCol->GetWidth();
	const int H = pCol->GetHeight();

	int AirTotal = 0;
	int AirUnavoidable = 0;
	int AirAvoidableMisses = 0;
	int AirSavedByAvoidFreeze = 0;

	// Sample open air cells every 4x4 across the entire Copy Love Box map where a tee could fall into freeze
	for(int y = 4; y < H - 4; y += 3)
	{
		for(int x = 4; x < W - 4; x += 3)
		{
			if(!IsSafeAirTile(x, y) || !HasHazardNear(x, y, 7))
				continue;
			// Skip if standing right on ground (already covered by ground tests)
			if(IsSolidTile(pCol, x, y + 1))
				continue;

			vec2 StartPos(x * 32.0f + 16.0f, y * 32.0f + 16.0f);
			for(float Vx : {-6.0f, 0.0f, 6.0f})
			{
				AirTotal++;
				auto Res = RunScenario(
					0,
					StartPos,
					vec2(Vx, 2.5f),
					50,
					[](int /*t*/, const CCharacterCore &) {
						CNetObj_PlayerInput In = {};
						In.m_Direction = 0;
						In.m_TargetY = -100;
						return In;
					},
					true,
					false,
					WEAPON_LASER);

				if(!Res.m_Froze)
				{
					AirSavedByAvoidFreeze++;
				}
				else
				{
					// Check if ANY rescue hook or air-jump + dir could have survived from StartPos
					bool AnyEscapeExists = false;
					CCharacterCore ProbeCore;
					ProbeCore.Init(&GameServer()->m_World.m_Core, pCol);
					ProbeCore.SetAntiPingInterfereCallback([](int, bool) {});
					ProbeCore.m_Pos = StartPos;
					ProbeCore.m_Vel = vec2(Vx, 2.5f);
					ProbeCore.m_Jumps = 2;
					ProbeCore.m_Jumped = 1;
					ProbeCore.m_Tuning = GameServer()->TuningList()[0];

					const auto &vSw = GameServer()->m_World.m_Core.m_vSwitchers;
					const CTeamsCore *pTeams = &GameServer()->m_pController->Teams().m_Core;

					for(int Dir : {-1, 0, 1})
					{
						if(ArgonAvoidFreeze::SimulatePathEx(pCol, pTeams, vSw, ProbeCore, Dir, 0, 1, 0, Dir, 1, 50, false, vec2(0, 0)) == -1 ||
							ArgonAvoidFreeze::SimulatePathEx(pCol, pTeams, vSw, ProbeCore, Dir, 0, 0, 0, Dir, 1, 50, false, vec2(0, 0)) == -1)
						{
							AnyEscapeExists = true;
							break;
						}
					}
					if(!AnyEscapeExists)
					{
						int Tx, Ty, Hd, Hj;
						if(ArgonAvoidFreeze::FindWallRescueHook(pCol, pTeams, vSw, ProbeCore, Res.m_FreezePos, false, &Tx, &Ty, &Hd, &Hj))
							AnyEscapeExists = true;
					}

					if(AnyEscapeExists)
					{
						AirAvoidableMisses++;
						if(AirAvoidableMisses <= 25)
						{
							std::printf("[AirAvoidableMiss] tile=(%d,%d) vx=%.1f frozeTick=%d freezePos=(%.1f,%.1f)\n",
								x, y, Vx, Res.m_FreezeTick, Res.m_FreezePos.x, Res.m_FreezePos.y);
						}
					}
					else
					{
						AirUnavoidable++;
					}
				}
			}
		}
	}

	std::printf("[FullMapAirDrop] Total=%d Saved=%d Unavoidable=%d AvoidableMisses=%d\n",
		AirTotal, AirSavedByAvoidFreeze, AirUnavoidable, AirAvoidableMisses);
	EXPECT_GT(AirTotal, 300);
	EXPECT_EQ(AirAvoidableMisses, 0);
}

TEST_F(CopyLoveBoxAvoidFreezeTest, FullMapWithLaserSelfUnfreezeInteraction)
{
	CCollision *pCol = GameServer()->Collision();
	const int W = pCol->GetWidth();
	const int H = pCol->GetHeight();

	int Tested = 0;
	int FrozenWithoutRecovery = 0;
	int LasersShot = 0;

	// Scan EVERY safe near-hazard tile across the full 387x250 map with WEAPON_LASER equipped
	// and BOTH AvoidFreeze + SelfAutoUnfreeze enabled (testing both ground jumps and double jumps).
	for(int y = 2; y < H - 2; ++y)
	{
		for(int x = 2; x < W - 2; ++x)
		{
			if(!IsSafeStandTile(x, y) || !HasHazardNear(x, y, 6))
				continue;

			vec2 StartPos(x * 32.0f + 16.0f, y * 32.0f + 17.0f);
			for(int Dir : {-1, 1})
			{
				for(int Pattern : {0, 1})
				{
					Tested++;
					auto Res = RunScenario(
						0,
						StartPos,
						vec2(0.0f, 0.0f),
						50,
						[Dir, Pattern](int t, const CCharacterCore &) {
							CNetObj_PlayerInput In = {};
							In.m_Direction = Dir;
							if(Pattern == 0)
								In.m_Jump = (t <= 6) ? 1 : 0;
							else
								In.m_Jump = (t == 1 || (t >= 8 && t <= 12)) ? 1 : 0;
							In.m_TargetY = -100;
							return In;
						},
						true,
						true,
						WEAPON_LASER,
						true);
					LasersShot += Res.m_LasersFired;
					if(Res.m_Froze)
					{
						FrozenWithoutRecovery++;
						if(FrozenWithoutRecovery <= 20)
						{
							std::printf("[LaserInteractFail] tile=(%d,%d) dir=%d pat=%d frozeTick=%d\n", x, y, Dir, Pattern, Res.m_FreezeTick);
						}
					}
				}
			}
		}
	}

	std::printf("[FullMapWithLaserSelfUnfreeze] Tested=%d Frozen=%d LasersShot=%d\n", Tested, FrozenWithoutRecovery, LasersShot);
	EXPECT_GT(Tested, 1500);
	EXPECT_EQ(FrozenWithoutRecovery, 0);
}

TEST_F(CopyLoveBoxAvoidFreezeTest, LaserSelfUnfreezePassThroughTest)
{
	CCollision *pCol = GameServer()->Collision();
	const int W = pCol->GetWidth();
	const int H = pCol->GetHeight();

	int Tested = 0;
	int LasersFired = 0;
	int UnfrozeCleanly = 0;
	int ShotMissed = 0;

	// With AvoidFreeze OFF and SelfAutoUnfreeze ON + WEAPON_LASER, jump/walk directly toward hazards
	// across Copy Love Box: whenever FindRicochetAngle commits a laser shot, the real server CLaser
	// bounce must reliably unfreeze the character!
	for(int y = 2; y < H - 2; y += 2)
	{
		for(int x = 2; x < W - 2; x += 2)
		{
			if(!IsSafeStandTile(x, y) || !HasHazardNear(x, y, 5))
				continue;

			vec2 StartPos(x * 32.0f + 16.0f, y * 32.0f + 17.0f);
			for(int Dir : {-1, 1})
			{
				Tested++;
				bool SawFreeze = false;
				auto Res = RunScenario(
					0,
					StartPos,
					vec2(0.0f, 0.0f),
					50,
					[Dir, &SawFreeze](int t, const CCharacterCore &Core) {
						if(Core.m_FreezeStart > 0 || Core.m_IsInFreeze)
							SawFreeze = true;
						CNetObj_PlayerInput In = {};
						In.m_Direction = SawFreeze ? 0 : Dir;
						In.m_Jump = (t <= 4) ? 1 : 0;
						In.m_TargetY = -100;
						return In;
					},
					false, // AvoidFreeze OFF to exercise real CLaser ricochet self-unfreeze
					true,
					WEAPON_LASER,
					true);

				if(Res.m_LasersFired > 0)
				{
					LasersFired++;
					if(!Res.m_Froze || Res.m_FirstLaserUnfrozeCleanly)
					{
						UnfrozeCleanly++;
					}
					else
					{
						ShotMissed++;
						if(ShotMissed <= 15)
						{
							std::printf("[LaserRicochetMiss] tile=(%d,%d) dir=%d lasers=%d freezeTick=%d pos=(%.1f,%.1f)\n",
								x, y, Dir, Res.m_LasersFired, Res.m_FreezeTick, Res.m_EndPos.x, Res.m_EndPos.y);
						}
					}
				}
			}
		}
	}

	std::printf("[LaserSelfUnfreezePassThrough] Tested=%d LaserTriggered=%d UnfrozeCleanly=%d ShotMissed=%d\n",
		Tested, LasersFired, UnfrozeCleanly, ShotMissed);
	EXPECT_GT(LasersFired, 10);
	EXPECT_EQ(ShotMissed, 0);
}

TEST_F(CopyLoveBoxAvoidFreezeTest, TwoTeeHookPullAndAvoidAcrossArenas)
{
	CCollision *pCol = GameServer()->Collision();
	const int W = pCol->GetWidth();
	const int H = pCol->GetHeight();
	const auto &vSw = GameServer()->m_World.m_Core.m_vSwitchers;
	const CTeamsCore *pTeams = &GameServer()->m_pController->Teams().m_Core;

	// Scan safe 2-tee arena pairs across Copy Love Box where two tees have clear LOS and hazard nearby
	struct SPair { vec2 m_Main; vec2 m_Enemy; };
	std::vector<SPair> vPairs;

	for(int y = 4; y < H - 4; y += 4)
	{
		for(int x = 4; x < W - 4; x += 4)
		{
			if(!IsSafeStandTile(x, y) || !HasHazardNear(x, y, 7))
				continue;
			vec2 MainPos(x * 32.0f + 16.0f, y * 32.0f + 17.0f);
			// Find a partner/enemy stand tile 3..8 tiles away with clear hook LOS
			for(int dx : {-6, -4, 4, 6})
			{
				int ex = x + dx;
				if(ex >= 2 && ex < W - 2 && IsSafeStandTile(ex, y))
				{
					vec2 EnPos(ex * 32.0f + 16.0f, y * 32.0f + 17.0f);
					if(pCol->IntersectLineTeleHook(MainPos, EnPos, nullptr, nullptr) == 0)
					{
						vPairs.push_back({MainPos, EnPos});
						break;
					}
				}
			}
		}
	}

	std::printf("[TwoTeeHookPull] ArenaPairs=%zu\n", vPairs.size());
	EXPECT_GT(vPairs.size(), 20u);

	int TestedPulls = 0;
	int MainFrozeWhenPulled = 0;
	int MainFrozeWhenHooking = 0;

	for(const auto &Pair : vPairs)
	{
		// Case A: Enemy hooks Main and pulls Main toward Enemy/freeze while Main tries to resist
		TestedPulls++;
		CCharacter *pMain = SpawnLaserTee(0, Pair.m_Main, vec2(0.0f, 0.0f), WEAPON_LASER);
		CCharacter *pEnemy = SpawnLaserTee(1, Pair.m_Enemy, vec2(0.0f, 0.0f), WEAPON_LASER);
		ASSERT_NE(pMain, nullptr);
		ASSERT_NE(pEnemy, nullptr);
		CPlayer *pP0 = GameServer()->m_apPlayers[0];
		CPlayer *pP1 = GameServer()->m_apPlayers[1];

		bool FrozeA = false;
		for(int t = 1; t <= 45; ++t)
		{
			if(IsChrFrozenOrDead(pMain))
			{
				FrozeA = true;
				break;
			}
			CNetObj_PlayerInput In0 = {};
			In0.m_TargetY = -100;

			const bool EnemyHookedUs = (pEnemy->Core()->HookedPlayer() == 0);
			SAvoidFreezeConfig Cfg;
			Cfg.m_LookaheadTicks = 22;
			Cfg.m_AllowJump = true;
			Cfg.m_AllowHook = true;
			Cfg.m_CheckStartIgnore = true;
			Cfg.m_StartIgnore = false;
			Cfg.m_InBlockCombat = true;
			Cfg.m_HasEnemyPuller = EnemyHookedUs;
			Cfg.m_EnemyPullerPos = pEnemy->Core()->m_Pos;
			Cfg.m_NoWeakHookAndBounce = (g_Config.m_SvNoWeakHook != 0);
			Cfg.m_PredTick = GameServer()->Server()->Tick();
			Cfg.m_LocalCid = 0;

			ArgonAvoidFreeze::ApplyAvoidFreeze(pCol, pTeams, vSw, *pMain->Core(), &In0, Cfg, false);

			CNetObj_PlayerInput In1 = {};
			vec2 AimToMain = normalize(pMain->Core()->m_Pos - pEnemy->Core()->m_Pos);
			In1.m_TargetX = round_to_int(AimToMain.x * 200.0f);
			In1.m_TargetY = round_to_int(AimToMain.y * 200.0f);
			In1.m_Hook = (t <= 25) ? 1 : 0;
			In1.m_Direction = (pEnemy->Core()->m_Pos.x < pMain->Core()->m_Pos.x) ? -1 : 1;

			AdvanceServerTick();
			pP0->OnDirectInput(&In0);
			pP0->OnPredictedEarlyInput(&In0);
			pP0->OnPredictedInput(&In0);
			pP1->OnDirectInput(&In1);
			pP1->OnPredictedEarlyInput(&In1);
			pP1->OnPredictedInput(&In1);
			GameServer()->OnTick();

			pMain = pP0->GetCharacter();
			pEnemy = pP1->GetCharacter();
		}
		if(FrozeA || IsChrFrozenOrDead(pMain))
		{
			MainFrozeWhenPulled++;
			if(MainFrozeWhenPulled <= 15)
			{
				std::printf("[EnemyPullFail] main=(%.1f,%.1f) enemy=(%.1f,%.1f)\n",
					Pair.m_Main.x, Pair.m_Main.y, Pair.m_Enemy.x, Pair.m_Enemy.y);
			}
		}

		// Case B: Main hooks Enemy while walking/jumping near freeze (tests CArgonHookAvoid + ApplyAvoidFreeze)
		pMain = SpawnLaserTee(0, Pair.m_Main, vec2(0.0f, 0.0f), WEAPON_LASER);
		pEnemy = SpawnLaserTee(1, Pair.m_Enemy, vec2(0.0f, 0.0f), WEAPON_LASER);
		bool FrozeB = false;
		for(int t = 1; t <= 40; ++t)
		{
			if(IsChrFrozenOrDead(pMain))
			{
				FrozeB = true;
				break;
			}
			CNetObj_PlayerInput In0 = {};
			vec2 AimToEn = normalize(pEnemy->Core()->m_Pos - pMain->Core()->m_Pos);
			In0.m_TargetX = round_to_int(AimToEn.x * 200.0f);
			In0.m_TargetY = round_to_int(AimToEn.y * 200.0f);
			In0.m_Hook = (t <= 22) ? 1 : 0;
			In0.m_Direction = (pEnemy->Core()->m_Pos.x > pMain->Core()->m_Pos.x) ? 1 : -1;

			CArgonHookAvoid HookAvoid(pCol, const_cast<CTeamsCore *>(pTeams), 0, g_Config.m_SvNoWeakHook != 0, GameServer()->Server()->Tick());
			HookAvoid.Add(*pMain->Core(), 0);
			HookAvoid.Add(*pEnemy->Core(), 1);
			if(!HookAvoid.Adjust(In0, 20, true, vSw))
			{
				SAvoidFreezeConfig Cfg;
				Cfg.m_LookaheadTicks = 20;
				Cfg.m_AllowJump = true;
				Cfg.m_AllowHook = true;
				Cfg.m_CheckStartIgnore = true;
				Cfg.m_StartIgnore = false;
				Cfg.m_InBlockCombat = true;
				Cfg.m_NoWeakHookAndBounce = (g_Config.m_SvNoWeakHook != 0);
				Cfg.m_PredTick = GameServer()->Server()->Tick();
				Cfg.m_LocalCid = 0;
				ArgonAvoidFreeze::ApplyAvoidFreeze(pCol, pTeams, vSw, *pMain->Core(), &In0, Cfg, false);
			}

			CNetObj_PlayerInput In1 = {};
			In1.m_TargetY = -100;

			AdvanceServerTick();
			pP0->OnDirectInput(&In0);
			pP0->OnPredictedEarlyInput(&In0);
			pP0->OnPredictedInput(&In0);
			pP1->OnDirectInput(&In1);
			pP1->OnPredictedEarlyInput(&In1);
			pP1->OnPredictedInput(&In1);
			GameServer()->OnTick();

			pMain = pP0->GetCharacter();
			pEnemy = pP1->GetCharacter();
		}
		if(FrozeB || IsChrFrozenOrDead(pMain))
		{
			MainFrozeWhenHooking++;
			if(MainFrozeWhenHooking <= 15)
			{
				std::printf("[MainHookFail] main=(%.1f,%.1f) enemy=(%.1f,%.1f)\n",
					Pair.m_Main.x, Pair.m_Main.y, Pair.m_Enemy.x, Pair.m_Enemy.y);
			}
		}
	}

	std::printf("[TwoTeeHookPull] Tested=%d PulledFail=%d HookingFail=%d\n",
		TestedPulls, MainFrozeWhenPulled, MainFrozeWhenHooking);
	EXPECT_EQ(MainFrozeWhenPulled, 0);
	EXPECT_EQ(MainFrozeWhenHooking, 0);
}

TEST_F(CopyLoveBoxAvoidFreezeTest, CoopAledMultiScenarioRescuesOnCopyLoveBox)
{
	CCollision *pCol = GameServer()->Collision();
	const CTeamsCore *pTeams = &GameServer()->m_pController->Teams().m_Core;
	const auto &vSw = GameServer()->m_World.m_Core.m_vSwitchers;

	auto FindFreezeEdgeSpots = [&]() {
		struct SEdgeSpot
		{
			vec2 m_FloorPos;
			int m_PitDir; // -1 if freeze pit is left of FloorPos, +1 if right of FloorPos
		};
		std::vector<SEdgeSpot> vSpots;
		const int W = pCol->GetWidth();
		const int H = pCol->GetHeight();
		for(int ty = 4; ty < H - 4; ty += 1)
		{
			for(int tx = 4; tx < W - 4; tx += 1)
			{
				if(!IsSafeStandTile(tx, ty))
					continue;
				const vec2 Pos(tx * 32.0f + 16.0f, ty * 32.0f + 17.0f);
				for(int Dir : {-1, 1})
				{
					const vec2 PitPos = Pos + vec2(Dir * 44.0f, 32.0f);
					const vec2 BackPos = Pos - vec2(Dir * 38.0f, 0.0f);
					const vec2 ClearAbovePit = Pos + vec2(Dir * 44.0f, -16.0f);
					if(!pCol->TestBox(BackPos, CCharacterCore::PhysicalSizeVec2()) &&
						!ArgonAvoidFreeze::IsHazardPos(pCol, vSw, 0, BackPos) &&
						!pCol->TestBox(Pos - vec2(Dir * 64.0f, 0.0f), CCharacterCore::PhysicalSizeVec2()) &&
						!ArgonAvoidFreeze::IsHazardPos(pCol, vSw, 0, Pos - vec2(Dir * 64.0f, 0.0f)) &&
						!pCol->TestBox(ClearAbovePit, CCharacterCore::PhysicalSizeVec2()) &&
						!pCol->TestBox(PitPos, CCharacterCore::PhysicalSizeVec2()) &&
						ArgonAvoidFreeze::IsHazardPos(pCol, vSw, 0, PitPos))
					{
						vSpots.push_back(SEdgeSpot{Pos, Dir});
					}
				}
			}
		}
		return vSpots;
	};

	auto RunCoopSim = [&](vec2 RescuerPos, vec2 PartnerPos, vec2 PartnerVel, bool StartPartnerFrozen, int MaxTicks) {
		struct SCoopOutcome
		{
			bool m_RescuerSafe = false;
			bool m_PartnerSafeAtEnd = false;
			bool m_UsedHammer = false;
			bool m_UsedReposition = false;
			bool m_UsedHook = false;
		} Out;

		CCharacter *pRescuer = SpawnLaserTee(0, RescuerPos, vec2(0.0f, 0.0f), WEAPON_HAMMER);
		CCharacter *pPartner = SpawnLaserTee(1, PartnerPos, PartnerVel, WEAPON_HAMMER);
		if(!pRescuer || !pPartner)
			return Out;
		CPlayer *pRescuerPl = GameServer()->m_apPlayers[0];
		CPlayer *pPartnerPl = GameServer()->m_apPlayers[1];
		if(!pRescuerPl || !pPartnerPl)
			return Out;

		if(StartPartnerFrozen)
			pPartner->Freeze(3);

		int HammerCd = 0;
		bool NeedRelease = false;
		int PrevFire = 0;

		for(int t = 0; t < MaxTicks; ++t)
		{
			pRescuer = pRescuerPl->GetCharacter();
			pPartner = pPartnerPl->GetCharacter();
			if(!pRescuer || !pPartner || !pRescuer->IsAlive() || !pPartner->IsAlive())
				break;
			if(IsChrFrozenOrDead(pRescuer))
				return Out;

			CNetObj_PlayerInput In0 = {};
			In0.m_TargetY = -100;
			In0.m_Fire = PrevFire;
			if(NeedRelease)
			{
				In0.m_Fire = (In0.m_Fire + 1) & ~1;
				NeedRelease = false;
			}
			if(HammerCd > 0)
				HammerCd--;

			const bool PartnerFrozenNow = (pPartner->m_FreezeTime > 0) || pPartner->Core()->m_IsInFreeze ||
				ArgonAvoidFreeze::IsHazardPos(pCol, vSw, 0, pPartner->Core()->m_Pos);

			ArgonAvoidFreeze::SCoopAledPlan Plan;
			if(ArgonAvoidFreeze::PlanCoopAledRescue(
				   pCol, pTeams, vSw, *pRescuer->Core(), *pPartner->Core(),
				   PartnerFrozenNow, false, true, HammerCd, g_Config.m_SvNoWeakHook != 0, &Plan))
			{
				if(Plan.m_Action == ArgonAvoidFreeze::COOP_ALED_HAMMER_NOW)
				{
					In0.m_WantedWeapon = WEAPON_HAMMER + 1;
					In0.m_TargetX = Plan.m_TargetX;
					In0.m_TargetY = Plan.m_TargetY;
					In0.m_Fire = (In0.m_Fire + ((In0.m_Fire & 1) ? 2 : 1)) & INPUT_STATE_MASK;
					HammerCd = 10;
					NeedRelease = true;
					Out.m_UsedHammer = true;
				}
				else if(Plan.m_Action == ArgonAvoidFreeze::COOP_ALED_REPOSITION_FOR_HAMMER)
				{
					In0.m_Direction = Plan.m_Direction;
					In0.m_Jump = Plan.m_Jump;
					Out.m_UsedReposition = true;
				}
				else if(Plan.m_Action == ArgonAvoidFreeze::COOP_ALED_HOOK_RESCUE)
				{
					In0.m_TargetX = Plan.m_TargetX;
					In0.m_TargetY = Plan.m_TargetY;
					In0.m_Hook = Plan.m_Hook;
					In0.m_Direction = Plan.m_Direction;
					In0.m_Jump = Plan.m_Jump;
					Out.m_UsedHook = true;
				}
			}

			SAvoidFreezeConfig Cfg;
			Cfg.m_LookaheadTicks = 18;
			Cfg.m_AllowJump = true;
			Cfg.m_AllowHook = true;
			Cfg.m_CheckStartIgnore = true;
			Cfg.m_StartIgnore = false;
			Cfg.m_NoWeakHookAndBounce = (g_Config.m_SvNoWeakHook != 0);
			Cfg.m_PredTick = GameServer()->Server()->Tick();
			Cfg.m_LocalCid = 0;
			ArgonAvoidFreeze::ApplyAvoidFreeze(pCol, pTeams, vSw, *pRescuer->Core(), &In0, Cfg, false);

			CNetObj_PlayerInput In1 = {};
			In1.m_TargetY = -100;

			AdvanceServerTick();
			PrevFire = In0.m_Fire;
			pRescuerPl->OnDirectInput(&In0);
			pRescuerPl->OnPredictedEarlyInput(&In0);
			pRescuerPl->OnPredictedInput(&In0);
			pPartnerPl->OnDirectInput(&In1);
			pPartnerPl->OnPredictedEarlyInput(&In1);
			pPartnerPl->OnPredictedInput(&In1);
			GameServer()->OnTick();
		}

		pRescuer = pRescuerPl->GetCharacter();
		pPartner = pPartnerPl->GetCharacter();
		Out.m_RescuerSafe = pRescuer && !IsChrFrozenOrDead(pRescuer);
		Out.m_PartnerSafeAtEnd = pPartner && !IsChrFrozenOrDead(pPartner);
		return Out;
	};

	const auto vEdges = FindFreezeEdgeSpots();
	ASSERT_GT((int)vEdges.size(), 10);

	// Scenario 1: Wrong-side safety check! Rescuer stands on the SAFE inner side, Partner is on the very edge
	// about to slip toward PitDir freeze. Blind hammer pushes Partner *toward* PitDir (INTO freeze)!
	// Verify PlanCoopAledRescue refuses blind unsafe hammer and either repositions/hooks or stays safe!
	int WrongSideTested = 0;
	int WrongSideSaved = 0;
	int WrongSideBlindSlammed = 0;
	for(size_t i = 0; i < vEdges.size(); i += std::max<size_t>(1, vEdges.size() / 24))
	{
		const auto &E = vEdges[i];
		const vec2 PartnerStart = E.m_FloorPos + vec2(E.m_PitDir * 14.0f, 0.0f);
		const vec2 RescuerStart = E.m_FloorPos - vec2(E.m_PitDir * 30.0f, 0.0f);
		if(pCol->TestBox(PartnerStart, CCharacterCore::PhysicalSizeVec2()) ||
			pCol->TestBox(RescuerStart, CCharacterCore::PhysicalSizeVec2()) ||
			ArgonAvoidFreeze::IsHazardPos(pCol, vSw, 0, PartnerStart) ||
			ArgonAvoidFreeze::IsHazardPos(pCol, vSw, 0, RescuerStart))
		{
			continue;
		}
		WrongSideTested++;
		const auto Res = RunCoopSim(RescuerStart, PartnerStart, vec2(E.m_PitDir * 5.0f, 0.0f), false, 45);
		if(Res.m_RescuerSafe && Res.m_PartnerSafeAtEnd)
			WrongSideSaved++;
		else if(Res.m_UsedHammer && !Res.m_UsedReposition && !Res.m_UsedHook)
			WrongSideBlindSlammed++;
	}

	// Scenario 2: Already frozen inside freeze tile / pit edge, Rescuer 90..210px away on safe floor
	// (including across freeze gaps!). Tests HookRescue -> Pull -> Hammer unfreeze combo!
	int PitFrozenTested = 0;
	int PitFrozenSaved = 0;
	int PitRescuerFroze = 0;
	int PitUsedHook = 0;
	const int W = pCol->GetWidth();
	const int H = pCol->GetHeight();
	for(int ty = 5; ty < H - 5; ty += 1)
	{
		for(int tx = 5; tx < W - 5; tx += 2)
		{
			const vec2 PitPos(tx * 32.0f + 16.0f, ty * 32.0f + 16.0f);
			if(pCol->TestBox(PitPos, CCharacterCore::PhysicalSizeVec2()) ||
				!ArgonAvoidFreeze::IsHazardPos(pCol, vSw, 0, PitPos))
			{
				continue;
			}
			// Find a standable safe shelf 3..6 tiles horizontally and -2..0 tiles vertically with clear solid LOS
			bool FoundForPit = false;
			for(int dy : {-1, -2, 0})
			{
				for(int dTiles : {3, 4, 5, 6})
				{
					for(int Dir : {-1, 1})
					{
						const int sx = tx + Dir * dTiles;
						const int sy = ty + dy;
						if(!IsSafeStandTile(sx, sy))
							continue;
						const vec2 Shelf(sx * 32.0f + 16.0f, sy * 32.0f + 17.0f);
						if(pCol->TestBox(Shelf - vec2(Dir * 32.0f, 0.0f), CCharacterCore::PhysicalSizeVec2()) ||
							ArgonAvoidFreeze::IsHazardPos(pCol, vSw, 0, Shelf - vec2(Dir * 32.0f, 0.0f)) ||
							pCol->IntersectLine(Shelf, PitPos, nullptr, nullptr) != 0)
						{
							continue;
						}
						CCharacterCore ShelfCore;
						ShelfCore.m_Pos = Shelf;
						if(ArgonAvoidFreeze::SimulatePathEx(pCol, pTeams, vSw, ShelfCore, 0, 0, 0, 0, 0, 0, 18) > 0)
							continue;

						PitFrozenTested++;
						const auto Res = RunCoopSim(Shelf, PitPos, vec2(0.0f, 0.0f), true, 90);
						if(!Res.m_RescuerSafe)
							PitRescuerFroze++;
						if(Res.m_UsedHook)
							PitUsedHook++;
						if(Res.m_RescuerSafe && Res.m_PartnerSafeAtEnd)
							PitFrozenSaved++;
						FoundForPit = true;
						break;
					}
					if(FoundForPit)
						break;
				}
				if(FoundForPit)
					break;
			}
			if(PitFrozenTested >= 30)
				break;
		}
		if(PitFrozenTested >= 30)
			break;
	}

	// Scenario 3: Frozen Partner on safe open floor close (<= 56px) with clear ceiling -> instant Hammer unfreeze!
	int CloseFrozenTested = 0;
	int CloseFrozenSaved = 0;
	for(int ty = 6; ty < H - 6; ty += 3)
	{
		for(int tx = 6; tx < W - 6; tx += 3)
		{
			if(!IsSafeStandTile(tx - 1, ty) || !IsSafeStandTile(tx, ty) || !IsSafeStandTile(tx + 1, ty) ||
				!IsSafeAirTile(tx - 1, ty - 1) || !IsSafeAirTile(tx, ty - 1) || !IsSafeAirTile(tx + 1, ty - 1) ||
				!IsSafeAirTile(tx - 1, ty - 2) || !IsSafeAirTile(tx, ty - 2) || !IsSafeAirTile(tx + 1, ty - 2) ||
				HasHazardNear(tx, ty, 2))
			{
				continue;
			}
			const vec2 RescuerStart(tx * 32.0f + 16.0f + 20.0f, ty * 32.0f + 17.0f);
			const vec2 PartnerStart(tx * 32.0f + 16.0f - 20.0f, ty * 32.0f + 17.0f);
			CloseFrozenTested++;
			const auto Res = RunCoopSim(RescuerStart, PartnerStart, vec2(0.0f, 0.0f), true, 30);
			if(Res.m_RescuerSafe && Res.m_PartnerSafeAtEnd && Res.m_UsedHammer)
				CloseFrozenSaved++;
			if(CloseFrozenTested >= 25)
				break;
		}
		if(CloseFrozenTested >= 25)
			break;
	}

	// Scenario 4: Imminent Edge Hammer Rescue (Partner sliding toward PitDir, Rescuer on PitDir side / between pit & partner -> save UP & BACK!)
	int EdgeSaveTested = 0;
	int EdgeSaveSaved = 0;
	for(size_t i = 0; i < vEdges.size(); i += std::max<size_t>(1, vEdges.size() / 24))
	{
		const auto &E = vEdges[i];
		const vec2 RescuerStart = E.m_FloorPos + vec2(E.m_PitDir * 6.0f, 0.0f);
		const vec2 PartnerStart = E.m_FloorPos - vec2(E.m_PitDir * 30.0f, 0.0f);
		if(pCol->TestBox(PartnerStart, CCharacterCore::PhysicalSizeVec2()) ||
			pCol->TestBox(RescuerStart, CCharacterCore::PhysicalSizeVec2()) ||
			ArgonAvoidFreeze::IsHazardPos(pCol, vSw, 0, PartnerStart) ||
			ArgonAvoidFreeze::IsHazardPos(pCol, vSw, 0, RescuerStart))
		{
			continue;
		}
		EdgeSaveTested++;
		const auto Res = RunCoopSim(RescuerStart, PartnerStart, vec2(E.m_PitDir * 9.0f, 0.0f), false, 35);
		if(Res.m_RescuerSafe && Res.m_PartnerSafeAtEnd)
			EdgeSaveSaved++;
	}

	std::printf("[CoopAled] WrongSide: %d/%d saved (blindSlam=%d) | PitHookRescue: %d/%d saved (hooked=%d, rescuerFroze=%d) | CloseUnfreeze: %d/%d saved | EdgeSave: %d/%d saved\n",
		WrongSideSaved, WrongSideTested, WrongSideBlindSlammed,
		PitFrozenSaved, PitFrozenTested, PitUsedHook, PitRescuerFroze,
		CloseFrozenSaved, CloseFrozenTested,
		EdgeSaveSaved, EdgeSaveTested);

	EXPECT_GT(WrongSideTested, 5);
	EXPECT_EQ(WrongSideBlindSlammed, 0);
	EXPECT_GT(CloseFrozenTested, 5);
	EXPECT_EQ(CloseFrozenSaved, CloseFrozenTested);
	EXPECT_GT(PitFrozenTested, 5);
	EXPECT_EQ(PitRescuerFroze, 0);
	EXPECT_GT(PitUsedHook, 0);
	EXPECT_GT(PitFrozenSaved, 0);
	EXPECT_GT(EdgeSaveTested, 5);
	EXPECT_GT(EdgeSaveSaved, EdgeSaveTested / 2);
}

TEST_F(CopyLoveBoxAvoidFreezeTest, CxxInstantKillAndNoPulloutShieldOnCopyLoveBox)
{
	CCollision *pCol = GameServer()->Collision();
	const CTeamsCore *pTeams = &GameServer()->m_pController->Teams().m_Core;
	const auto &vSw = GameServer()->m_World.m_Core.m_vSwitchers;
	const int W = pCol->GetWidth();
	const int H = pCol->GetHeight();

	int KillTested = 0, KillFrozeEnemy = 0;
	for(int ty = 4; ty < H - 4; ++ty)
	{
		for(int tx = 4; tx < W - 4; ++tx)
		{
			if(!IsSafeStandTile(tx, ty))
				continue;
			const vec2 FloorPos(tx * 32.0f + 16.0f, ty * 32.0f + 17.0f);
			for(int Dir : {-1, 1})
			{
				const vec2 PitPos = FloorPos + vec2(Dir * 44.0f, 32.0f);
				const vec2 BackPos = FloorPos - vec2(Dir * 38.0f, 0.0f);
				if(pCol->TestBox(BackPos, CCharacterCore::PhysicalSizeVec2()) ||
					ArgonAvoidFreeze::IsHazardPos(pCol, vSw, 0, BackPos) ||
					pCol->TestBox(PitPos, CCharacterCore::PhysicalSizeVec2()) ||
					!ArgonAvoidFreeze::IsHazardPos(pCol, vSw, 0, PitPos))
				{
					continue;
				}
				const vec2 SelfStart = BackPos;
				const vec2 EnemyStart = FloorPos + vec2(Dir * 10.0f, 0.0f);
				if(pCol->TestBox(EnemyStart, CCharacterCore::PhysicalSizeVec2()) ||
					ArgonAvoidFreeze::IsHazardPos(pCol, vSw, 0, EnemyStart))
				{
					continue;
				}
				CCharacter *pSelf = SpawnLaserTee(0, SelfStart, vec2(0.0f, 0.0f), WEAPON_HAMMER);
				CCharacter *pEnemy = SpawnLaserTee(1, EnemyStart, vec2(0.0f, 0.0f), WEAPON_HAMMER);
				ASSERT_NE(pSelf, nullptr);
				ASSERT_NE(pEnemy, nullptr);
				CPlayer *pP0 = GameServer()->m_apPlayers[0];
				CPlayer *pP1 = GameServer()->m_apPlayers[1];
				{
					CNetObj_PlayerInput Neutral = {};
					Neutral.m_TargetY = -100;
					AdvanceServerTick();
					pP0->OnDirectInput(&Neutral);
					pP0->OnPredictedEarlyInput(&Neutral);
					pP0->OnPredictedInput(&Neutral);
					pP1->OnDirectInput(&Neutral);
					pP1->OnPredictedEarlyInput(&Neutral);
					pP1->OnPredictedInput(&Neutral);
					GameServer()->OnTick();
					pSelf = pP0->GetCharacter();
					pEnemy = pP1->GetCharacter();
					if(!pSelf || !pEnemy)
						continue;
				}
				int Tx = 0, Ty = 0;
				if(!ArgonAvoidFreeze::PlanInstantKillHammer(
					   pCol, pTeams, vSw, *pSelf->Core(), *pEnemy->Core(), false, g_Config.m_SvNoWeakHook != 0, &Tx, &Ty))
				{
					continue;
				}
				KillTested++;
				bool Froze = false;
				for(int t = 0; t < 18; ++t)
				{
					CNetObj_PlayerInput In0 = {};
					if(t == 0)
					{
						In0.m_WantedWeapon = WEAPON_HAMMER + 1;
						In0.m_TargetX = Tx;
						In0.m_TargetY = Ty;
						In0.m_Fire = 1;
					}
					else
					{
						In0.m_TargetY = -100;
					}
					CNetObj_PlayerInput In1 = {};
					In1.m_TargetY = -100;
					In1.m_Direction = -Dir; // Enemy tries to air-strafe back out!
					AdvanceServerTick();
					pP0->OnDirectInput(&In0);
					pP0->OnPredictedEarlyInput(&In0);
					pP0->OnPredictedInput(&In0);
					pP1->OnDirectInput(&In1);
					pP1->OnPredictedEarlyInput(&In1);
					pP1->OnPredictedInput(&In1);
					GameServer()->OnTick();
					pEnemy = pP1->GetCharacter();
					if(IsChrFrozenOrDead(pEnemy))
					{
						Froze = true;
						break;
					}
				}
				if(Froze)
					KillFrozeEnemy++;
				if(KillTested >= 20)
					break;
			}
			if(KillTested >= 20)
				break;
		}
		if(KillTested >= 20)
			break;
	}

	// Test ShouldReleaseHookOnFrozenEnemy across 1-tile freeze pockets on Copy Love Box
	int HookReleaseTested = 0, HookReleasedCleanly = 0;
	for(int ty = 5; ty < H - 5 && HookReleaseTested < 15; ++ty)
	{
		for(int tx = 5; tx < W - 5 && HookReleaseTested < 15; ++tx)
		{
			const vec2 FrzPos(tx * 32.0f + 16.0f, ty * 32.0f + 17.0f);
			if(pCol->TestBox(FrzPos, CCharacterCore::PhysicalSizeVec2()) ||
				!ArgonAvoidFreeze::IsHazardPos(pCol, vSw, 0, FrzPos) ||
				!IsSolidTile(pCol, tx, ty + 1))
			{
				continue;
			}
			for(int Dir : {-1, 1})
			{
				if(ArgonAvoidFreeze::IsHazardPos(pCol, vSw, 0, FrzPos + vec2(Dir * 32.0f, 0.0f)) ||
					!IsSafeStandTile(tx + Dir * 2, ty) ||
					!IsSafeStandTile(tx + Dir * 3, ty))
				{
					continue;
				}
				const vec2 SelfPos((tx + Dir * 3) * 32.0f + 16.0f, ty * 32.0f + 17.0f);
				CCharacter *pSelf = SpawnLaserTee(0, SelfPos, vec2((float)Dir * 3.0f, 0.0f), WEAPON_HAMMER);
				CCharacter *pEnemy = SpawnLaserTee(1, FrzPos, vec2(0.0f, 0.0f), WEAPON_HAMMER);
				if(!pSelf || !pEnemy)
					continue;
				pEnemy->Freeze(3);
				CCharacterCore SelfSim = *pSelf->Core();
				CCharacterCore EnemySim = *pEnemy->Core();
				SelfSim.SetHookedPlayer(1);
				SelfSim.m_HookState = HOOK_GRABBED;
				SelfSim.m_HookPos = FrzPos;

				HookReleaseTested++;
				if(ArgonAvoidFreeze::ShouldReleaseHookOnFrozenEnemy(
					   pCol, pTeams, vSw, SelfSim, EnemySim, true, Dir, g_Config.m_SvNoWeakHook != 0))
				{
					HookReleasedCleanly++;
				}
				break;
			}
		}
	}

	// Test ShouldSuppressUnfreezeHammer on isolated/edge freeze tiles bordering dry standable floor
	int UnfreezeTested = 0, UnfreezeSuppressed = 0;
	for(int ty = 5; ty < H - 5 && UnfreezeTested < 15; ++ty)
	{
		for(int tx = 5; tx < W - 5 && UnfreezeTested < 15; ++tx)
		{
			const vec2 FrzPos(tx * 32.0f + 16.0f, ty * 32.0f + 17.0f);
			if(pCol->TestBox(FrzPos, CCharacterCore::PhysicalSizeVec2()) ||
				!ArgonAvoidFreeze::IsHazardPos(pCol, vSw, 0, FrzPos))
			{
				continue;
			}
			for(int Dir : {-1, 1})
			{
				if(!IsSafeAirTile(tx + Dir, ty) || !IsSafeAirTile(tx + Dir, ty - 1) || !IsSafeAirTile(tx + Dir * 2, ty - 1))
					continue;
				const vec2 FrzEdgePos(FrzPos.x + (float)Dir * 10.0f, FrzPos.y - 6.0f);
				const vec2 KnockFromSelf(FrzPos.x - (float)Dir * 18.0f, FrzPos.y - 24.0f);
				if(pCol->TestBox(KnockFromSelf, CCharacterCore::PhysicalSizeVec2()) ||
					ArgonAvoidFreeze::IsHazardPos(pCol, vSw, 0, KnockFromSelf) ||
					pCol->TestBox(FrzEdgePos, CCharacterCore::PhysicalSizeVec2()))
				{
					continue;
				}
				CCharacter *pSelf = SpawnLaserTee(0, KnockFromSelf, vec2(0.0f, 0.0f), WEAPON_HAMMER);
				CCharacter *pEnemy = SpawnLaserTee(1, FrzEdgePos, vec2(0.0f, 0.0f), WEAPON_HAMMER);
				if(!pSelf || !pEnemy)
					continue;
				pEnemy->Freeze(3);
				UnfreezeTested++;
				if(ArgonAvoidFreeze::ShouldSuppressUnfreezeHammer(
					   pCol, pTeams, vSw, *pSelf->Core(), *pEnemy->Core(), true, (int)(FrzEdgePos.x - KnockFromSelf.x), (int)(FrzEdgePos.y - KnockFromSelf.y), g_Config.m_SvNoWeakHook != 0))
				{
					UnfreezeSuppressed++;
				}
				break;
			}
		}
	}

	std::printf("[CxxKill&NoPullout] KillHammer: %d/%d froze | ShouldRelease1TileHook: %d/%d released | SuppressUnfreeze: %d/%d\n",
		KillFrozeEnemy, KillTested, HookReleasedCleanly, HookReleaseTested, UnfreezeSuppressed, UnfreezeTested);
	EXPECT_GT(KillTested, 5);
	EXPECT_EQ(KillFrozeEnemy, KillTested);
	EXPECT_GT(HookReleaseTested, 3);
	EXPECT_GT(HookReleasedCleanly, HookReleaseTested / 2);
	EXPECT_GT(UnfreezeTested, 3);
	EXPECT_GT(UnfreezeSuppressed, UnfreezeTested / 2);
}
