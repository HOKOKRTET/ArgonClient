#include <node_api.h>

#include <engine/shared/config.h>
#include <game/gamecore.h>
#include <game/mapitems.h>
#include <game/teamscore.h>
#include <algorithm>
#include <cmath>
#include <condition_variable>
#include <functional>
#include <mutex>
#include <thread>
#include <vector>

#define private public
#include <game/collision.h>
#undef private

CConfig g_Config;

namespace {
constexpr int STATE = 14, PLAN = 7, RESULT = 9, TICKS = 24;
struct Map {
	std::vector<CTile> Tiles, Front;
	CCollision Collision;
};

struct Runtime;
void Finalize(napi_env, void *pData, void *);


template<class T>
T *Array(napi_env Env, napi_value Val, napi_typedarray_type Wanted, size_t &N)
{
	napi_typedarray_type Type;
	void *pData;
	return napi_get_typedarray_info(Env, Val, &Type, &N, &pData, nullptr, nullptr) == napi_ok && Type == Wanted ? static_cast<T *>(pData) : nullptr;
}

napi_value Error(napi_env Env, const char *pMessage)
{
	napi_throw_type_error(Env, nullptr, pMessage);
	return nullptr;
}

napi_value Create(napi_env Env, napi_callback_info Info)
{
	size_t Count = 3, N = 0;
	napi_value Args[3];
	int32_t W, H;
	napi_get_cb_info(Env, Info, &Count, Args, nullptr, nullptr);
	if(Count != 3 || napi_get_value_int32(Env, Args[0], &W) != napi_ok ||
		napi_get_value_int32(Env, Args[1], &H) != napi_ok || W < 1 || H < 1 || W > 8192 || H > 8192)
		return Error(Env, "Invalid map dimensions");
	auto *pTiles = Array<uint8_t>(Env, Args[2], napi_uint8_array, N);
	const size_t Cells = (size_t)W * H;
	if(!pTiles || N != 4 * Cells)
		return Error(Env, "Expected game tiles, flags, front tiles and flags");
	auto *pMap = new Map;
	pMap->Tiles.resize(Cells);
	pMap->Front.resize(Cells);
	for(size_t i = 0; i < Cells; ++i)
	{
		pMap->Tiles[i].m_Index = pTiles[i];
		pMap->Tiles[i].m_Flags = pTiles[Cells + i];
		pMap->Front[i].m_Index = pTiles[2 * Cells + i];
		pMap->Front[i].m_Flags = pTiles[3 * Cells + i];
	}
	pMap->Collision.m_Width = W;
	pMap->Collision.m_Height = H;
	pMap->Collision.m_pTiles = pMap->Tiles.data();
	pMap->Collision.m_pFront = pMap->Front.data();
	napi_value Out;
	napi_create_external(Env, pMap, Finalize, nullptr, &Out);
	return Out;
}

int TileStatus(CCollision &Col, vec2 Pos)
{
	const int Index = Col.GetPureMapIndex(Pos);
	const int A = Col.GetTileIndex(Index), B = Col.GetFrontTileIndex(Index);
	if(A == TILE_DEATH || B == TILE_DEATH)
		return 2;
	if(A == TILE_FREEZE || B == TILE_FREEZE || A == TILE_DFREEZE || B == TILE_DFREEZE)
		return 1;
	return 0;
}

void Simulate(Map &M, const int32_t *pStart, const int32_t *pPlan, int32_t *pResult)
{
	CWorldCore World;
	CTeamsCore Teams;
	CCharacterCore Tee[2];
	int Freeze[2]{}, Out[2]{}, FrozenTicks[2]{};
	int Hit = 0, Grab = 0;
	for(int i = 0; i < 2; ++i)
	{
		const int32_t *p = pStart + STATE * i;
		auto &Core = Tee[i];
		Core.Init(&World, &M.Collision, &Teams);
		Core.Reset();
		Core.m_Id = i;
		Core.m_Pos = vec2(p[0], p[1]);
		Core.m_Vel = vec2(p[2], p[3]) / 256.0f;
		Core.m_Jumped = p[4];
		Core.m_JumpedTotal = p[5];
		Core.m_Direction = p[6];
		Core.m_HookState = p[7];
		Core.m_HookPos = vec2(p[8], p[9]);
		Core.m_HookDir = vec2(p[10], p[11]) / 256.0f;
		Core.m_HookTick = p[12];
		Core.SetHookedPlayer(p[13] == 1 ? 1 - i : -1);
		Freeze[i] = p[13] >= 2 ? p[13] - 1 : 0;
		World.m_apCharacters[i] = &Core;
	}

	for(int t = 0; t < TICKS; ++t)
	{
		const vec2 Delta = Tee[1].m_Pos - Tee[0].m_Pos;
		const int AimX = (int)Delta.x + (Delta.x == 0 && Delta.y == 0);
		const int AimY = (int)Delta.y + pPlan[6];
		if(t == pPlan[5] && !Freeze[0] && !Out[0] && !Out[1])
		{
			const vec2 Start = Tee[0].m_Pos + normalize(vec2(AimX, AimY)) * 21.0f;
			if(distance(Tee[1].m_Pos, Start) < 42.0f)
			{
				const vec2 HitDir = Delta == vec2(0, 0) ? vec2(0, -1) : normalize(Delta);
				const vec2 Old = Tee[1].m_Vel;
				const int Restrictions = M.Collision.GetMoveRestrictions(Tee[1].m_Pos);
				const vec2 Boost = ClampVel(Restrictions, Old + normalize(HitDir + vec2(0, -1.1f)) * 10.0f) - Old;
				Tee[1].m_Vel = ClampVel(Restrictions, Old + vec2(0, -1) + Boost);
				Freeze[1] = 0;
				Hit++;
			}
		}
		for(int i = 1; i >= 0; --i)
		{
			if(Out[i]) continue;
			auto &Core = Tee[i];
			Core.m_Input = {};
			if(i == 0)
			{
				Core.m_Input.m_Direction = pPlan[t < 8 ? 0 : 1];
				Core.m_Input.m_Jump = t == pPlan[2];
				Core.m_Input.m_Hook = t >= pPlan[3] && t < pPlan[4];
				Core.m_Input.m_TargetX = AimX;
				Core.m_Input.m_TargetY = AimY;
			}
			else
			{
				Core.m_Input.m_Direction = pStart[STATE + 6];
				Core.m_Input.m_Hook = pStart[STATE + 7] >= HOOK_FLYING;
				Core.m_Input.m_TargetX = -AimX;
				Core.m_Input.m_TargetY = -(int)Delta.y;
			}
			if(Freeze[i])
			{
				Freeze[i]--;
				if(Freeze[i] == 1) Freeze[i] = 0;
				Core.m_Input.m_Direction = Core.m_Input.m_Jump = Core.m_Input.m_Hook = 0;
			}
			Core.Tick(true, false);
		}
		for(int i = 1; i >= 0; --i)
		{
			if(Out[i]) continue;
			auto &Core = Tee[i];
			Core.TickDeferred();
			if(Core.m_Jumped > 1 && Core.m_JumpedTotal < 1)
				Core.m_Jumped = 1;
			const int Status = TileStatus(M.Collision, Core.m_Pos);
			if(Status == 2)
			{
				Out[i] = 1;
				World.m_apCharacters[i] = nullptr;
			}
			else if(Status == 1 && !Freeze[i])
				Freeze[i] = 150;
			FrozenTicks[i] += Out[i] || Freeze[i] > 0;
		}
		Grab += !Out[0] && Tee[0].HookedPlayer() == 1;
		for(int i = 1; i >= 0; --i)
		{
			if(Out[i]) continue;
			Tee[i].Move();
			Tee[i].Quantize();
		}
	}
	int EnemySealedEnd = Out[1] ? 1 : 0;
	if(!EnemySealedEnd && Freeze[1] > 0)
	{
		int FinalStatus = TileStatus(M.Collision, Tee[1].m_Pos);
		if(FinalStatus == 2)
			EnemySealedEnd = 1;
		else
		{
			CCharacterCore Coast = Tee[1];
			World.m_apCharacters[0] = nullptr;
			World.m_apCharacters[1] = &Coast;
			Coast.SetHookedPlayer(-1);
			Coast.m_HookState = HOOK_IDLE;
			for(int ct = 0; ct < 24; ++ct)
			{
				Coast.m_Input = {};
				Coast.Tick(true, false);
				Coast.TickDeferred();
				Coast.Move();
				Coast.Quantize();
				FinalStatus = TileStatus(M.Collision, Coast.m_Pos);
				if(FinalStatus == 2)
					break;
			}
			if(FinalStatus != 0)
				EnemySealedEnd = 1;
		}
	}
	pResult[0] = FrozenTicks[0];
	pResult[1] = FrozenTicks[1];
	pResult[2] = Hit;
	pResult[3] = Grab;
	pResult[4] = (int)Tee[0].m_Pos.x;
	pResult[5] = (int)Tee[0].m_Pos.y;
	pResult[6] = (int)Tee[1].m_Pos.x;
	pResult[7] = (int)Tee[1].m_Pos.y;
	pResult[8] = EnemySealedEnd;
}

class BatchPool
{
	std::mutex m_Run;
	std::mutex m_Mutex;
	std::condition_variable m_WorkReady;
	std::condition_variable m_AllDone;
	std::function<void(size_t, size_t)> m_RunRange;
	std::vector<std::jthread> m_Workers;
	size_t m_Generation = 0, m_Count = 0;
	int m_Threads = 0, m_Pending = 0;
	bool m_Stopping = false;

	void Work(int Id, size_t Seen)
	{
		std::unique_lock Lock(m_Mutex);
		for(;;)
		{
			m_WorkReady.wait(Lock, [&] { return m_Stopping || Seen != m_Generation; });
			if(m_Stopping)
				return;
			Seen = m_Generation;
			if(Id >= m_Threads)
				continue;
			const size_t First = m_Count * Id / m_Threads;
			const size_t Last = m_Count * (Id + 1) / m_Threads;
			Lock.unlock();
			m_RunRange(First, Last);
			Lock.lock();
			if(--m_Pending == 0)
				m_AllDone.notify_one();
		}
	}

public:
	~BatchPool()
	{
		{
			const std::lock_guard Lock(m_Mutex);
			m_Stopping = true;
		}
		m_WorkReady.notify_all();
		m_Workers.clear();
	}

	void Evaluate(int Threads, size_t Count, const std::function<void(size_t, size_t)> &Run)
	{
		if(Threads == 1)
		{
			Run(0, Count);
			return;
		}
		const std::lock_guard SingleCall(m_Run);
		for(int Id = (int)m_Workers.size() + 1; Id < Threads; ++Id)
			m_Workers.emplace_back([this, Id, Seen = m_Generation] { Work(Id, Seen); });

		std::unique_lock Lock(m_Mutex);
		m_RunRange = Run;
		m_Count = Count;
		m_Threads = Threads;
		m_Pending = Threads - 1;
		++m_Generation;
		m_WorkReady.notify_all();
		Lock.unlock();
		Run(0, Count / Threads);
		Lock.lock();
		m_AllDone.wait(Lock, [&] { return m_Pending == 0; });
		m_RunRange = {};
	}
};

struct Runtime { BatchPool Pool; };

void Finalize(napi_env, void *pMap, void *) { delete static_cast<Map *>(pMap); }
void Dispose(napi_env, void *pRuntime, void *) { delete static_cast<Runtime *>(pRuntime); }

napi_value Evaluate(napi_env Env, napi_callback_info Info)
{
	size_t Count = 5, States, Plans, Results;
	napi_value Args[5];
	void *pMap = nullptr;
	int32_t Threads;
	napi_get_cb_info(Env, Info, &Count, Args, nullptr, nullptr);
	if(Count != 5 || napi_get_value_external(Env, Args[0], &pMap) != napi_ok ||
		napi_get_value_int32(Env, Args[4], &Threads) != napi_ok || Threads < 1 || Threads > 8)
		return Error(Env, "Expected map, state, plans, output, threads");
	const auto *pStates = Array<int32_t>(Env, Args[1], napi_int32_array, States);
	const auto *pPlans = Array<int32_t>(Env, Args[2], napi_int32_array, Plans);
	auto *pOut = Array<int32_t>(Env, Args[3], napi_int32_array, Results);
	const size_t N = Plans / PLAN;
	if(!pStates || !pPlans || !pOut || States != 2 * STATE || Plans % PLAN || Results != N * RESULT)
		return Error(Env, "Unexpected array size");

	const auto Run = [&](size_t First, size_t Last) {
		for(size_t i = First; i < Last; ++i)
			Simulate(*static_cast<Map *>(pMap), pStates, pPlans + i * PLAN, pOut + i * RESULT);
	};
	void *pInstance = nullptr;
	napi_get_instance_data(Env, &pInstance);
	static_cast<Runtime *>(pInstance)->Pool.Evaluate(Threads, N, Run);
	napi_value Undefined;
	napi_get_undefined(Env, &Undefined);
	return Undefined;
}
}

NAPI_MODULE_INIT()
{
	napi_set_instance_data(env, new Runtime, Dispose, nullptr);
	napi_property_descriptor Props[] = {
		{"create", nullptr, Create, nullptr, nullptr, nullptr, napi_default, nullptr},
		{"evaluate", nullptr, Evaluate, nullptr, nullptr, nullptr, napi_default, nullptr},
	};
	napi_define_properties(env, exports, 2, Props);
	return exports;
}

