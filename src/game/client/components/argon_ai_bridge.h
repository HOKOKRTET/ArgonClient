#ifndef GAME_CLIENT_COMPONENTS_ARGON_AI_BRIDGE_H
#define GAME_CLIENT_COMPONENTS_ARGON_AI_BRIDGE_H

#include <engine/client.h>
#include <engine/shared/protocol.h>

#include <cstdint>
#include <deque>
#include <string>
#include <vector>

struct SBridgeBotCfg
{
	int m_Slot = 0;
	int m_OwnId = -1;
	bool m_Active = false;
	bool m_Strong = true;
	bool m_Experimental = false;
	bool m_FinishBlock = true;
	const char *m_pWbMode = "off"; // "off", "auto", "left", "right"
	const char *m_pTargetName = "";
	int m_PartnerId = -1;
	const char *m_pPartnerName = "";
	const char *m_pPartnerClan = "";
	int m_SecondPartnerId = -1;
	const char *m_pSecondPartnerName = "";
	const char *m_pExtraFriends = "";
	const char *m_pExtraWars = "";
	const char *m_pName = "";
	const char *m_pClan = "";
	const char *m_pSkin = "default";
	const char *m_pHost = "127.0.0.1";
	int m_Port = 8303;
};

struct SBridgeInput
{
	bool m_Valid = false;
	int m_Tick = -1;
	int m_OwnId = -1;
	int m_Revision = 0;
	int64_t m_RecvTime = 0;
	int m_Dir = 0;
	int m_Jump = 0;
	int m_Fire = 0;
	int m_Hook = 0;
	int m_TargetX = 300;
	int m_TargetY = 0;
	int m_WantedWeapon = 1;
	int m_PlayerFlags = 1;
	bool m_InFight = true;
};

class CArgonAiNodeBridge
{
public:
	~CArgonAiNodeBridge();

	bool EnsureStarted();
	void Poll();
	void Shutdown();

	bool IsConnected() const { return m_Connected && m_Ready; }

	bool HasSentMap(const char *pMapName) const;
	void SendMap(const char *pMapName, const char *pMapPath, const void *pBytes = nullptr, int NumBytes = 0);
	void SendConfig(const SBridgeBotCfg &Cfg);
	bool SendCommand(int Slot, const char *pCommand);
	bool ConsumeReply(std::string &Out);
	void SendLine(const std::string &JsonLine);

	bool HasFreshInput(int Slot, int MaxAgeMs = 450) const;
	const SBridgeInput &GetInput(int Slot) const;
	bool ConsumeKillRequest(int Slot);
	bool ConsumeSayRequest(int Slot, std::string &OutText);
	int ThirdBotClientId() const { return m_ThirdBotClientId; }

private:
	bool StartProcess(uint16_t ListenPort);
	void HandleLine(const std::string &Line);
	void FlushOut();

	uintptr_t m_ListenSock = ~uintptr_t(0);
	uintptr_t m_ClientSock = ~uintptr_t(0);
	void *m_hProcess = nullptr;
	void *m_hJob = nullptr;

	bool m_Started = false;
	bool m_Connected = false;
	bool m_Ready = false;
	int64_t m_LastStartAttemptTime = 0;

	std::string m_RecvBuf;
	std::deque<std::string> m_SendQueue;
	size_t m_SendOffset = 0;

	static constexpr int MAX_BOT_SLOTS = 3; // 0=Main, 1=Dummy, 2=3rd Bot (direct UDP)

	SBridgeInput m_aLatestInput[NUM_DUMMIES];
	bool m_aKillRequested[NUM_DUMMIES] = {false, false};
	std::deque<std::string> m_aPendingSay[NUM_DUMMIES];
	std::deque<std::string> m_ReplyQueue;
	int m_aRevision[MAX_BOT_SLOTS] = {};
	bool m_aActive[MAX_BOT_SLOTS] = {};
	int m_ThirdBotClientId = -1;
	std::string m_LastMapKey;
	std::string m_aLastCfgKey[MAX_BOT_SLOTS];
	bool m_aLastExperimental[MAX_BOT_SLOTS] = {};
	bool m_aLastFinishBlock[MAX_BOT_SLOTS] = {};
};

#endif
