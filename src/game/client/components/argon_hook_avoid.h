#ifndef GAME_CLIENT_COMPONENTS_ARGON_HOOK_AVOID_H
#define GAME_CLIENT_COMPONENTS_ARGON_HOOK_AVOID_H

#include <game/collision.h>
#include <game/gamecore.h>
#include <game/mapitems.h>
#include <game/teamscore.h>

#include <algorithm>
#include <vector>

// Run the same hook, collision, movement and rounding steps as prediction.
// All hooks must point into this private world, never back into live prediction.
class CArgonHookAvoid
{
	CCollision *m_pCollision;
	CTeamsCore *m_pTeams;
	CWorldCore m_World;
	std::vector<CCharacterCore> m_vStart;
	std::vector<CCharacterCore> m_vActors;
	int m_LocalId;
	bool m_NoWeak;
	int m_Tick;

	bool Hazard(int Index, int Id) const
	{
		const auto Dangerous = [](int Tile) {
			return Tile == TILE_FREEZE || Tile == TILE_DFREEZE || Tile == TILE_LFREEZE || Tile == TILE_DEATH;
		};
		constexpr int POWERUP_FREEZE_TILE = ENTITY_OFFSET + ENTITY_HEALTH_1;
		if(Dangerous(m_pCollision->GetTileIndex(Index)) || Dangerous(m_pCollision->GetFrontTileIndex(Index)))
			return true;
		if(m_pCollision->GetTileIndex(Index) == POWERUP_FREEZE_TILE || m_pCollision->GetFrontTileIndex(Index) == POWERUP_FREEZE_TILE)
			return true;
		if(!Dangerous(m_pCollision->GetSwitchType(Index)) && m_pCollision->GetSwitchType(Index) != POWERUP_FREEZE_TILE)
			return false;
		const int Number = m_pCollision->GetSwitchNumber(Index);
		return Number <= 0 || Number >= (int)m_World.m_vSwitchers.size() ||
			m_World.m_vSwitchers[Number].m_aStatus[m_pTeams->Team(Id)];
	}

	bool Unsafe(vec2 Prev, vec2 Pos) const
	{
		const int Index = m_pCollision->GetPureMapIndex(Pos);
		if(Hazard(Index, m_LocalId))
			return true;
		if(Index != m_pCollision->GetPureMapIndex(Prev))
		{
			for(int Crossed : m_pCollision->GetMapIndices(Prev, Pos))
				if(Hazard(Crossed, m_LocalId))
					return true;
		}
		const float Radius = CCharacterCore::PhysicalSize() / 3.0f;
		for(float X : {-Radius, Radius})
			for(float Y : {-Radius, Radius})
				if(m_pCollision->GetCollisionAt(Pos.x + X, Pos.y + Y) == TILE_DEATH ||
					m_pCollision->GetFrontCollisionAt(Pos.x + X, Pos.y + Y) == TILE_DEATH)
					return true;
		const int W = m_pCollision->GetWidth();
		const int H = m_pCollision->GetHeight();
		const int BaseTx = std::clamp(round_to_int(Pos.x) / 32, 0, W - 1);
		const int BaseTy = std::clamp(round_to_int(Pos.y) / 32, 0, H - 1);
		constexpr int POWERUP_FREEZE_TILE = ENTITY_OFFSET + ENTITY_HEALTH_1;
		for(int dy = -2; dy <= 2; ++dy)
			for(int dx = -2; dx <= 2; ++dx)
			{
				const int tx = BaseTx + dx, ty = BaseTy + dy;
				if(tx < 0 || ty < 0 || tx >= W || ty >= H)
					continue;
				const int TileIdx = ty * W + tx;
				const bool HasPf = m_pCollision->GetTileIndex(TileIdx) == POWERUP_FREEZE_TILE ||
					m_pCollision->GetFrontTileIndex(TileIdx) == POWERUP_FREEZE_TILE ||
					(m_pCollision->GetSwitchType(TileIdx) == POWERUP_FREEZE_TILE &&
						(m_pCollision->GetSwitchNumber(TileIdx) <= 0 || m_pCollision->GetSwitchNumber(TileIdx) >= (int)m_World.m_vSwitchers.size() ||
							m_World.m_vSwitchers[m_pCollision->GetSwitchNumber(TileIdx)].m_aStatus[m_pTeams->Team(m_LocalId)]));
				if(HasPf && distance(Pos, vec2(tx * 32.0f + 16.0f, ty * 32.0f + 16.0f)) < 48.25f)
					return true;
			}
		return false;
	}

	struct SPath
	{
		int m_Danger = 0;
		int m_Away = 0;
		bool m_PlayerHook = false;
		bool m_Flying = false;
	};

	SPath Trace(const CNetObj_PlayerInput &Input, int Ticks, int HoldTicks, int BrakeDir)
	{
		m_vActors = m_vStart;
		for(auto &Core : m_vActors)
		{
			Core.SetCoreWorld(&m_World, m_pCollision, m_pTeams);
			m_World.m_apCharacters[Core.m_Id] = &Core;
		}
		auto &Me = *m_World.m_apCharacters[m_LocalId];
		Me.m_Input = Input;
		const float StartX = Me.m_Pos.x;
		SPath Result;
		Result.m_PlayerHook = Me.HookedPlayer() >= 0;

		for(int Tick = 1; Tick <= Ticks; ++Tick)
		{
			const vec2 Prev = Me.m_Pos;
			if(Tick > HoldTicks)
			{
				// A single counter-step, then coast. Correct again only if the
				// moving target drags us back towards the original edge.
				const float Clearance = (Me.m_Pos.x - StartX) * BrakeDir;
				Me.m_Input.m_Direction = Clearance < 1.0f && Me.m_Vel.x * BrakeDir < 0.35f ? BrakeDir : 0;
			}
			for(auto &Core : m_vActors)
			{
				if(Core.m_Id != m_LocalId)
				{
					const bool Frozen = Core.m_DeepFrozen || Core.m_FreezeEnd > m_Tick + Tick - 1 ||
						Hazard(m_pCollision->GetPureMapIndex(Core.m_Pos), Core.m_Id);
					Core.m_Input.m_Direction = Frozen || Core.m_LiveFrozen ? 0 : Core.m_Direction;
					Core.m_Input.m_Jump = 0;
					Core.m_Input.m_Hook = !Frozen && (Core.m_HookState == HOOK_GRABBED || Core.m_HookState == HOOK_FLYING);
				}
				Core.Tick(true, !m_NoWeak);
				Result.m_PlayerHook |= Core.HookedPlayer() == m_LocalId ||
					(Core.m_Id == m_LocalId && Core.HookedPlayer() >= 0);
			}
			if(m_NoWeak)
				for(auto &Core : m_vActors)
					Core.TickDeferred();
			for(auto &Core : m_vActors)
			{
				Core.Move();
				Core.Quantize();
				if(Core.m_EndlessHook)
					Core.m_HookTick = 0;
			}
			if(Unsafe(Prev, Me.m_Pos))
			{
				Result.m_Danger = Tick;
				Result.m_Flying = Me.m_HookState == HOOK_FLYING;
				Result.m_Away = Me.m_Pos.x > StartX ? -1 : Me.m_Pos.x < StartX ? 1 :
					(Me.m_HookPos.x >= Me.m_Pos.x ? -1 : 1);
				break;
			}
		}
		return Result;
	}

public:
	CArgonHookAvoid(CCollision *pCollision, CTeamsCore *pTeams, int LocalId, bool NoWeak, int Tick) :
		m_pCollision(pCollision), m_pTeams(pTeams), m_LocalId(LocalId), m_NoWeak(NoWeak), m_Tick(Tick)
	{
	}

	void Add(const CCharacterCore &Source, int Id)
	{
		auto &Core = m_vStart.emplace_back(Source);
		Core.m_Id = Id;
		Core.SetAntiPingInterfereCallback([](int, bool) {});
	}

	// False means that there is no player hook on this path. Leave ordinary
	// walking, wall hooks and the emergency rescue hook to the regular Avoid.
	bool Adjust(CNetObj_PlayerInput &Input, int Ticks, bool AllowJump, const std::vector<SSwitchers> &vSwitchers)
	{
		if(m_vStart.size() < 2 || std::none_of(m_vStart.begin(), m_vStart.end(), [&](const CCharacterCore &Core) { return Core.m_Id == m_LocalId; }))
			return false;
		if(!vSwitchers.empty())
			m_World.m_vSwitchers = vSwitchers;
		const SPath Original = Trace(Input, Ticks, Ticks, 0);
		if(!Original.m_PlayerHook && !Original.m_Flying)
			return false;
		if(!Original.m_Danger)
			return true;

		const int Away = Original.m_Away;
		CNetObj_PlayerInput Best = Input;
		int BestTicks = Original.m_Danger;
		auto Try = [&](int Dir, int Jump, int Hook, int Hold, int Brake) {
			CNetObj_PlayerInput Candidate = Input;
			Candidate.m_Direction = Dir;
			Candidate.m_Jump = Jump;
			Candidate.m_Hook = Hook;
			const SPath Path = Trace(Candidate, Ticks, Hold, Brake);
			if(!Path.m_Danger)
			{
				Input = Candidate;
				return true;
			}
			if(Path.m_Danger > BestTicks)
			{
				Best = Candidate;
				BestTicks = Path.m_Danger;
			}
			return false;
		};

		// Let the user approach the last safe pixel if braking a tick later
		// still works. Never change the cursor or fire while compensating.
		if(Original.m_Danger > 2 && (Try(Input.m_Direction, Input.m_Jump, Input.m_Hook, 1, 0) ||
			Try(Input.m_Direction, Input.m_Jump, Input.m_Hook, 1, Away)))
			return true;

		const auto Escape = [&](int Hook, int Jump) {
			if(Try(0, Jump, Hook, Ticks, 0))
				return true;
			for(int Dir : {Away, -Away})
			{
				if(Try(Dir, Jump, Hook, 1, 0) || Try(Dir, Jump, Hook, 1, Dir) ||
					Try(Dir, Jump, Hook, 3, Dir) || Try(Dir, Jump, Hook, Ticks, 0))
					return true;
			}
			return false;
		};
		if(Escape(Input.m_Hook, Input.m_Jump) ||
			((Input.m_Jump || AllowJump) && Escape(Input.m_Hook, !Input.m_Jump)))
			return true;

		// Let go when holding the hook freezes within 11 ticks, steering cannot save us, and
		// releasing actually prevents the impact over the full horizon.
		const auto HeldBest = Best;
		if(Input.m_Hook && (BestTicks <= 11 || !Original.m_PlayerHook) && (Escape(0, Input.m_Jump) ||
			((Input.m_Jump || AllowJump) && Escape(0, !Input.m_Jump))))
			return true;
		if(!Original.m_PlayerHook)
			return false;
		Input = HeldBest;
		return true;
	}
};

#endif

