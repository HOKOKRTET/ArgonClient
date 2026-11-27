#ifndef GAME_CLIENT_COMPONENTS_ARGON_TAS_H
#define GAME_CLIENT_COMPONENTS_ARGON_TAS_H

#include <base/vmath.h>
#include <engine/console.h>
#include <generated/protocol.h>

#include <string>
#include <vector>

class CGameClient;
class CArgon;

enum ETasState
{
	TAS_STATE_IDLE = 0,
	TAS_STATE_RECORDING,
	TAS_STATE_PLAYBACK,
};

struct STasFrame
{
	CNetObj_PlayerInput m_Input;
	vec2 m_Pos;
	vec2 m_Vel;
	int m_TargetX;
	int m_TargetY;
	int m_Weapon;
	bool m_InFreeze;
	bool m_Alive;
};

class CArgonTas
{
public:
	static constexpr int MAX_TAS_PARTS = 4;

	CArgonTas();

	void Init(CGameClient *pGameClient, CArgon *pArgon);
	void OnConsoleInit(IConsole *pConsole);
	void OnReset();
	void OnRender();
	void OnNewSnapshot();

	// Input handling hook
	void HandleInput(CNetObj_PlayerInput *pInput, int DummyIndex);

	// Controls
	void StartRecording();
	void StopRecording();
	void ToggleRecord();

	void StartPlayback();
	void StopPlayback();
	void TogglePlay();

	void TogglePause();
	void ResetSection();
	void Clear();

	void SwapPart();
	void Rewind(int Ticks);
	void Forward(int Ticks);

	void CleanInputs();
	void ApplyFakeAim();
	void ApplyGodMode();

	// File I/O
	void RefreshRecords();
	bool SaveRecord(const char *pName);
	bool LoadRecord(const char *pName);
	bool DeleteRecord(const char *pName);

	// Visuals
	void RenderPath();
	void RenderHUD();

	// State accessors
	int State() const { return m_State; }
	bool IsRecording() const { return m_State == TAS_STATE_RECORDING; }
	bool IsPlaying() const { return m_State == TAS_STATE_PLAYBACK; }
	bool IsPaused() const { return m_Paused; }
	int CurrentTick() const { return m_CurrentTick; }
	int CurrentPart() const { return m_CurrentPart; }
	int TotalTicks(int Part = -1) const;

	const std::vector<std::string> &GetRecordNames() const { return m_vRecordNames; }
	int GetSelectedRecordIndex() const { return m_SelectedRecordIndex; }
	void SetSelectedRecordIndex(int Index);

	// Helper for pair system
	int GetPartTee(int PartIndex, int SlotInPair) const;

private:
	CGameClient *m_pGameClient = nullptr;
	CArgon *m_pArgon = nullptr;

	int m_State = TAS_STATE_IDLE;
	bool m_Paused = false;
	int m_CurrentTick = 0;
	int m_CurrentPart = 0;

	std::vector<STasFrame> m_aParts[MAX_TAS_PARTS];

	// Triggers tracking
	bool m_WasInFreeze = false;
	bool m_WasAlive = true;
	vec2 m_LastPos = vec2(0.0f, 0.0f);
	int64_t m_LastResetTime = 0;

	// Records
	std::vector<std::string> m_vRecordNames;
	int m_SelectedRecordIndex = -1;

	void Notify(const char *pMsg);
	void SendChatCommand(const char *pCmd);

	static int RecordScanCallback(const char *pName, int IsDir, int DirType, void *pUser);

	// Console callbacks
	static void ConRecord(IConsole::IResult *pResult, void *pUserData);
	static void ConPlay(IConsole::IResult *pResult, void *pUserData);
	static void ConPause(IConsole::IResult *pResult, void *pUserData);
	static void ConClear(IConsole::IResult *pResult, void *pUserData);
	static void ConReset(IConsole::IResult *pResult, void *pUserData);
	static void ConSwapPart(IConsole::IResult *pResult, void *pUserData);
	static void ConRewind(IConsole::IResult *pResult, void *pUserData);
	static void ConForward(IConsole::IResult *pResult, void *pUserData);
	static void ConCleanInputs(IConsole::IResult *pResult, void *pUserData);
	static void ConFakeAim(IConsole::IResult *pResult, void *pUserData);
	static void ConGod(IConsole::IResult *pResult, void *pUserData);
	static void ConSaveRecord(IConsole::IResult *pResult, void *pUserData);
	static void ConLoadRecord(IConsole::IResult *pResult, void *pUserData);
	static void ConDeleteRecord(IConsole::IResult *pResult, void *pUserData);
	static void ConRefreshRecords(IConsole::IResult *pResult, void *pUserData);
};

#endif
