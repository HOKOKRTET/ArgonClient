#include "argon_ai_bridge.h"

#include <base/detect.h>
#include <base/time.h>
#include <engine/shared/config.h>

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstring>

#ifdef CONF_FAMILY_WINDOWS
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#endif

namespace
{
void AppendJsonEscaped(std::string &Dst, const char *pStr)
{
	Dst.push_back('"');
	if(pStr)
	{
		for(const unsigned char *p = (const unsigned char *)pStr; *p != 0; p++)
		{
			unsigned char c = *p;
			switch(c)
			{
			case '"': Dst.append("\\\""); break;
			case '\\': Dst.append("\\\\"); break;
			case '\b': Dst.append("\\b"); break;
			case '\f': Dst.append("\\f"); break;
			case '\n': Dst.append("\\n"); break;
			case '\r': Dst.append("\\r"); break;
			case '\t': Dst.append("\\t"); break;
			default:
				if(c < 0x20)
				{
					char aBuf[8];
					std::snprintf(aBuf, sizeof(aBuf), "\\u%04x", (unsigned)c);
					Dst.append(aBuf);
				}
				else
				{
					Dst.push_back((char)c);
				}
				break;
			}
		}
	}
	Dst.push_back('"');
}

void AppendBase64(std::string &Dst, const uint8_t *pData, int Len)
{
	static const char s_aB64[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
	for(int i = 0; i < Len; i += 3)
	{
		uint32_t b = (uint32_t)pData[i] << 16;
		if(i + 1 < Len)
			b |= (uint32_t)pData[i + 1] << 8;
		if(i + 2 < Len)
			b |= (uint32_t)pData[i + 2];
		Dst.push_back(s_aB64[(b >> 18) & 63]);
		Dst.push_back(s_aB64[(b >> 12) & 63]);
		Dst.push_back((i + 1 < Len) ? s_aB64[(b >> 6) & 63] : '=');
		Dst.push_back((i + 2 < Len) ? s_aB64[b & 63] : '=');
	}
}

bool ExtractJsonInt(const std::string &Json, const char *pKey, int &Out)
{
	std::string Needle = std::string("\"") + pKey + "\":";
	size_t Pos = Json.find(Needle);
	if(Pos == std::string::npos)
		return false;
	Pos += Needle.size();
	while(Pos < Json.size() && (Json[Pos] == ' ' || Json[Pos] == '\t'))
		Pos++;
	if(Pos >= Json.size())
		return false;
	bool Neg = false;
	if(Json[Pos] == '-')
	{
		Neg = true;
		Pos++;
	}
	if(Pos >= Json.size() || !std::isdigit((unsigned char)Json[Pos]))
		return false;
	long long Val = 0;
	while(Pos < Json.size() && std::isdigit((unsigned char)Json[Pos]))
	{
		Val = Val * 10 + (Json[Pos] - '0');
		Pos++;
	}
	Out = (int)(Neg ? -Val : Val);
	return true;
}

bool ExtractJsonString(const std::string &Json, const char *pKey, std::string &Out)
{
	std::string Needle = std::string("\"") + pKey + "\":\"";
	size_t Pos = Json.find(Needle);
	if(Pos == std::string::npos)
		return false;
	Pos += Needle.size();
	Out.clear();
	while(Pos < Json.size())
	{
		char c = Json[Pos++];
		if(c == '"')
			return true;
		if(c == '\\' && Pos < Json.size())
		{
			char Esc = Json[Pos++];
			switch(Esc)
			{
			case '"': Out.push_back('"'); break;
			case '\\': Out.push_back('\\'); break;
			case 'n': Out.push_back('\n'); break;
			case 'r': Out.push_back('\r'); break;
			case 't': Out.push_back('\t'); break;
			default: Out.push_back(Esc); break;
			}
		}
		else
		{
			Out.push_back(c);
		}
	}
	return false;
}
} // namespace

CArgonAiNodeBridge::~CArgonAiNodeBridge()
{
	Shutdown();
}

void CArgonAiNodeBridge::Shutdown()
{
#ifdef CONF_FAMILY_WINDOWS
	SOCKET ClientSock = (SOCKET)m_ClientSock;
	if(ClientSock != INVALID_SOCKET && m_ClientSock != ~uintptr_t(0))
	{
		static const char s_Shutdown[] = "{\"type\":\"shutdown\"}\n";
		send(ClientSock, s_Shutdown, (int)sizeof(s_Shutdown) - 1, 0);
		closesocket(ClientSock);
	}
	SOCKET ListenSock = (SOCKET)m_ListenSock;
	if(ListenSock != INVALID_SOCKET && m_ListenSock != ~uintptr_t(0))
		closesocket(ListenSock);
	if(m_hJob)
	{
		CloseHandle((HANDLE)m_hJob);
		m_hJob = nullptr;
	}
	if(m_hProcess)
	{
		TerminateProcess((HANDLE)m_hProcess, 0);
		CloseHandle((HANDLE)m_hProcess);
		m_hProcess = nullptr;
	}
#endif
	m_ListenSock = ~uintptr_t(0);
	m_ClientSock = ~uintptr_t(0);
	m_Started = false;
	m_Connected = false;
	m_Ready = false;
	m_RecvBuf.clear();
	m_SendQueue.clear();
	m_ReplyQueue.clear();
	m_SendOffset = 0;
	m_LastMapKey.clear();
	m_ThirdBotClientId = -1;
	for(int d = 0; d < NUM_DUMMIES; d++)
	{
		m_aLatestInput[d] = SBridgeInput{};
		m_aKillRequested[d] = false;
		m_aPendingSay[d].clear();
	}
	for(int s = 0; s < MAX_BOT_SLOTS; s++)
	{
		m_aLastCfgKey[s].clear();
		m_aActive[s] = false;
		m_aLastExperimental[s] = false;
		m_aLastFinishBlock[s] = false;
	}
}

bool CArgonAiNodeBridge::StartProcess(uint16_t ListenPort)
{
#ifdef CONF_FAMILY_WINDOWS
	wchar_t aExePath[MAX_PATH] = {};
	wchar_t aExeDir[MAX_PATH] = {};
	DWORD ExeLen = GetModuleFileNameW(nullptr, aExePath, MAX_PATH);
	if(ExeLen > 0 && ExeLen < MAX_PATH)
	{
		wcsncpy_s(aExeDir, aExePath, _TRUNCATE);
		wchar_t *pSlash = wcsrchr(aExeDir, L'\\');
		if(pSlash)
			*pSlash = L'\0';
	}

	wchar_t aCand0[MAX_PATH] = {};
	wchar_t aCand1[MAX_PATH] = {};
	wchar_t aCand2[MAX_PATH] = {};
	wchar_t aScript0[MAX_PATH] = {};
	wchar_t aScript1[MAX_PATH] = {};
	wchar_t aScript2[MAX_PATH] = {};
	if(aExeDir[0])
	{
		_snwprintf_s(aCand0, _TRUNCATE, L"%s\\ddnet-ai", aExeDir);
		_snwprintf_s(aScript0, _TRUNCATE, L"%s\\src\\bot\\ipcBridge.ts", aCand0);
		_snwprintf_s(aCand1, _TRUNCATE, L"%s\\..\\ddnet-ai", aExeDir);
		_snwprintf_s(aScript1, _TRUNCATE, L"%s\\src\\bot\\ipcBridge.ts", aCand1);
	}
	wcsncpy_s(aCand2, L"C:\\Users\\stass\\mybots\\ddnet-ai", _TRUNCATE);
	wcsncpy_s(aScript2, L"C:\\Users\\stass\\mybots\\ddnet-ai\\src\\bot\\ipcBridge.ts", _TRUNCATE);

	const wchar_t *pWorkDir = nullptr;
	const wchar_t *pBridgeScript = nullptr;
	const wchar_t *apDirs[] = { aCand0, aCand1, aCand2 };
	const wchar_t *apScripts[] = { aScript0, aScript1, aScript2 };
	for(int i = 0; i < 3; i++)
	{
		if(apScripts[i][0] && GetFileAttributesW(apScripts[i]) != INVALID_FILE_ATTRIBUTES)
		{
			pWorkDir = apDirs[i];
			pBridgeScript = apScripts[i];
			break;
		}
	}
	if(!pBridgeScript || !pWorkDir)
		return false;

	wchar_t aNodePath[MAX_PATH] = {};
	if(SearchPathW(nullptr, L"node.exe", nullptr, MAX_PATH, aNodePath, nullptr) == 0)
	{
		static const wchar_t *apFallbacks[] = {
			L"C:\\Program Files\\nodejs\\node.exe",
			L"C:\\Program Files (x86)\\nodejs\\node.exe",
		};
		bool Found = false;
		for(const wchar_t *pCand : apFallbacks)
		{
			if(GetFileAttributesW(pCand) != INVALID_FILE_ATTRIBUTES)
			{
				wcsncpy_s(aNodePath, pCand, _TRUNCATE);
				Found = true;
				break;
			}
		}
		if(!Found)
			return false;
	}

	HANDLE hJob = CreateJobObjectW(nullptr, nullptr);
	if(hJob)
	{
		JOBOBJECT_EXTENDED_LIMIT_INFORMATION Info = {};
		Info.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
		SetInformationJobObject(hJob, JobObjectExtendedLimitInformation, &Info, sizeof(Info));
	}

	wchar_t aCmdLine[1024];
	_snwprintf_s(
		aCmdLine,
		_TRUNCATE,
		L"\"%s\" \"%s\" --port %u",
		aNodePath,
		pBridgeScript,
		(unsigned)ListenPort);

	STARTUPINFOW Si = {};
	Si.cb = sizeof(Si);
	Si.dwFlags = STARTF_USESHOWWINDOW;
	Si.wShowWindow = SW_HIDE;
	PROCESS_INFORMATION Pi = {};

	BOOL Ok = CreateProcessW(
		aNodePath,
		aCmdLine,
		nullptr,
		nullptr,
		FALSE,
		CREATE_NO_WINDOW,
		nullptr,
		pWorkDir,
		&Si,
		&Pi);

	if(!Ok)
	{
		if(hJob)
			CloseHandle(hJob);
		return false;
	}

	if(hJob)
		AssignProcessToJobObject(hJob, Pi.hProcess);
	CloseHandle(Pi.hThread);
	m_hProcess = (void *)Pi.hProcess;
	m_hJob = (void *)hJob;
	return true;
#else
	(void)ListenPort;
	return false;
#endif
}

bool CArgonAiNodeBridge::EnsureStarted()
{
#ifdef CONF_FAMILY_WINDOWS
	if(m_Started)
	{
		if(m_hProcess && WaitForSingleObject((HANDLE)m_hProcess, 0) != WAIT_TIMEOUT)
		{
			Shutdown();
		}
		else
		{
			return true;
		}
	}

	int64_t Now = time_get();
	int64_t Freq = time_freq();
	if(m_LastStartAttemptTime != 0 && (Now - m_LastStartAttemptTime) < Freq * 3)
		return false;
	m_LastStartAttemptTime = Now;

	static bool s_WsaInit = false;
	if(!s_WsaInit)
	{
		WSADATA Wsa;
		if(WSAStartup(MAKEWORD(2, 2), &Wsa) != 0)
			return false;
		s_WsaInit = true;
	}

	SOCKET ListenSock = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
	if(ListenSock == INVALID_SOCKET)
		return false;

	u_long NonBlock = 1;
	ioctlsocket(ListenSock, FIONBIO, &NonBlock);

	sockaddr_in Addr = {};
	Addr.sin_family = AF_INET;
	Addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
	Addr.sin_port = 0;
	if(bind(ListenSock, (const sockaddr *)&Addr, sizeof(Addr)) != 0 || listen(ListenSock, 1) != 0)
	{
		closesocket(ListenSock);
		return false;
	}

	int AddrLen = sizeof(Addr);
	if(getsockname(ListenSock, (sockaddr *)&Addr, &AddrLen) != 0)
	{
		closesocket(ListenSock);
		return false;
	}

	uint16_t Port = ntohs(Addr.sin_port);
	m_ListenSock = (uintptr_t)ListenSock;
	if(!StartProcess(Port))
	{
		closesocket(ListenSock);
		m_ListenSock = ~uintptr_t(0);
		return false;
	}

	m_Started = true;
	return true;
#else
	return false;
#endif
}

void CArgonAiNodeBridge::HandleLine(const std::string &Line)
{
	std::string Type;
	if(!ExtractJsonString(Line, "type", Type))
		return;

	if(Type == "ready")
	{
		m_Ready = true;
		return;
	}

	int Slot = 0;
	ExtractJsonInt(Line, "slot", Slot);
	if(Slot < 0 || Slot >= MAX_BOT_SLOTS)
		return;

	if(Type == "reply")
	{
		std::string Text;
		if(ExtractJsonString(Line, "text", Text) && !Text.empty() && m_ReplyQueue.size() < 32)
		{
			const char *pTag = Slot == 2 ? "[AI Bot3] " : (Slot == g_Config.m_ClDummy ? "[AI Main] " : "[AI Dummy] ");
			m_ReplyQueue.push_back(std::string(pTag) + Text);
		}
		return;
	}
	if(Type == "slot_id" && Slot == 2)
	{
		int OwnId = -1;
		if(ExtractJsonInt(Line, "ownId", OwnId))
			m_ThirdBotClientId = (OwnId >= 0 && OwnId < MAX_CLIENTS) ? OwnId : -1;
		return;
	}
	if(Slot >= NUM_DUMMIES)
		return;

	int Revision = 0;
	if(!m_aActive[Slot] || !ExtractJsonInt(Line, "revision", Revision) || Revision != m_aRevision[Slot])
		return;

	if(Type == "input")
	{
		SBridgeInput In;
		In.m_Valid = true;
		In.m_RecvTime = time_get();
		In.m_Revision = Revision;
		if(!ExtractJsonInt(Line, "ownId", In.m_OwnId) || !ExtractJsonInt(Line, "tick", In.m_Tick) || In.m_Tick <= 0)
			return;
		ExtractJsonInt(Line, "dir", In.m_Dir);
		ExtractJsonInt(Line, "jump", In.m_Jump);
		ExtractJsonInt(Line, "fire", In.m_Fire);
		ExtractJsonInt(Line, "hook", In.m_Hook);
		ExtractJsonInt(Line, "tx", In.m_TargetX);
		ExtractJsonInt(Line, "ty", In.m_TargetY);
		ExtractJsonInt(Line, "weapon", In.m_WantedWeapon);
		ExtractJsonInt(Line, "flags", In.m_PlayerFlags);
		std::string ModeStr;
		if(ExtractJsonString(Line, "mode", ModeStr))
			In.m_InFight = (ModeStr == "fight");
		m_aLatestInput[Slot] = In;
	}
	else if(Type == "kill")
	{
		m_aKillRequested[Slot] = true;
	}
	else if(Type == "say")
	{
		std::string Text;
		if(ExtractJsonString(Line, "text", Text) && (Text == "/kill" || Text == "/showall 1") && m_aPendingSay[Slot].size() < 8)
			m_aPendingSay[Slot].push_back(Text);
	}
}

void CArgonAiNodeBridge::FlushOut()
{
#ifdef CONF_FAMILY_WINDOWS
	if(!m_Connected)
		return;
	SOCKET ClientSock = (SOCKET)m_ClientSock;
	while(!m_SendQueue.empty())
	{
		const std::string &Front = m_SendQueue.front();
		const int Rem = (int)(Front.size() - m_SendOffset);
		if(Rem <= 0)
		{
			m_SendQueue.pop_front();
			m_SendOffset = 0;
			continue;
		}
		int Sent = send(ClientSock, Front.data() + m_SendOffset, Rem, 0);
		if(Sent == SOCKET_ERROR)
		{
			int Err = WSAGetLastError();
			if(Err == WSAEWOULDBLOCK)
				break;
			Shutdown();
			break;
		}
		m_SendOffset += (size_t)Sent;
		if(m_SendOffset >= Front.size())
		{
			m_SendQueue.pop_front();
			m_SendOffset = 0;
		}
	}
#endif
}

void CArgonAiNodeBridge::Poll()
{
#ifdef CONF_FAMILY_WINDOWS
	if(!m_Started)
		return;

	if(m_hProcess && WaitForSingleObject((HANDLE)m_hProcess, 0) != WAIT_TIMEOUT)
	{
		Shutdown();
		return;
	}

	if(!m_Connected && m_ListenSock != ~uintptr_t(0))
	{
		SOCKET ClientSock = accept((SOCKET)m_ListenSock, nullptr, nullptr);
		if(ClientSock != INVALID_SOCKET)
		{
			u_long NonBlock = 1;
			ioctlsocket(ClientSock, FIONBIO, &NonBlock);
			int NoDelay = 1;
			setsockopt(ClientSock, IPPROTO_TCP, TCP_NODELAY, (const char *)&NoDelay, sizeof(NoDelay));
			m_ClientSock = (uintptr_t)ClientSock;
			m_Connected = true;
			closesocket((SOCKET)m_ListenSock);
			m_ListenSock = ~uintptr_t(0);
		}
	}

	if(!m_Connected)
		return;

	FlushOut();

	SOCKET ClientSock = (SOCKET)m_ClientSock;
	char aBuf[8192];
	for(int iter = 0; iter < 8; iter++)
	{
		int Recv = recv(ClientSock, aBuf, (int)sizeof(aBuf), 0);
		if(Recv > 0)
		{
			m_RecvBuf.append(aBuf, (size_t)Recv);
			for(;;)
			{
				size_t Nl = m_RecvBuf.find('\n');
				if(Nl == std::string::npos)
					break;
				std::string Line = m_RecvBuf.substr(0, Nl);
				m_RecvBuf.erase(0, Nl + 1);
				if(!Line.empty() && Line.back() == '\r')
					Line.pop_back();
				if(!Line.empty())
					HandleLine(Line);
			}
		}
		else if(Recv == 0)
		{
			Shutdown();
			return;
		}
		else
		{
			int Err = WSAGetLastError();
			if(Err == WSAEWOULDBLOCK)
				break;
			Shutdown();
			return;
		}
	}
#endif
}

void CArgonAiNodeBridge::SendLine(const std::string &JsonLine)
{
	if(!m_Connected)
		return;
	// Never drop a map or configuration while keeping snapshots that depend on it.
	// If the peer stops reading, reconnect with a fresh map and input state.
	if(m_SendQueue.size() > 64)
	{
		Shutdown();
		return;
	}
	m_SendQueue.push_back(JsonLine);
	if(m_SendQueue.back().empty() || m_SendQueue.back().back() != '\n')
		m_SendQueue.back().push_back('\n');
	FlushOut();
}

bool CArgonAiNodeBridge::HasSentMap(const char *pMapName) const
{
	if(!m_Connected || !pMapName || !pMapName[0] || m_LastMapKey.empty())
		return false;
	return m_LastMapKey == pMapName;
}

void CArgonAiNodeBridge::SendMap(const char *pMapName, const char *pMapPath, const void *pBytes, int NumBytes)
{
	if(!m_Connected || !pMapName || !pMapName[0])
		return;

	if(m_LastMapKey == pMapName)
		return;
	m_LastMapKey = pMapName;

	std::string Msg = "{\"type\":\"map\",\"name\":";
	AppendJsonEscaped(Msg, pMapName);
	if(pBytes && NumBytes > 0)
	{
		Msg.append(",\"b64\":\"");
		Msg.reserve(Msg.size() + (size_t)((NumBytes * 4) / 3) + 16);
		AppendBase64(Msg, (const uint8_t *)pBytes, NumBytes);
		Msg.push_back('"');
	}
	else if(pMapPath && pMapPath[0])
	{
		Msg.append(",\"path\":");
		AppendJsonEscaped(Msg, pMapPath);
	}
	Msg.append("}\n");
	SendLine(Msg);
}

void CArgonAiNodeBridge::SendConfig(const SBridgeBotCfg &Cfg)
{
	if(!m_Connected || Cfg.m_Slot < 0 || Cfg.m_Slot >= MAX_BOT_SLOTS)
		return;

	std::string Msg = "{\"type\":\"cfg\",\"slot\":" + std::to_string(Cfg.m_Slot) +
		",\"ownId\":" + std::to_string(Cfg.m_OwnId) +
		",\"active\":" + (Cfg.m_Active ? "true" : "false") +
		",\"strong\":" + (Cfg.m_Strong ? "true" : "false") +
		",\"wbMode\":";
	AppendJsonEscaped(Msg, Cfg.m_pWbMode ? Cfg.m_pWbMode : "off");
	Msg.append(",\"targetName\":");
	AppendJsonEscaped(Msg, Cfg.m_pTargetName ? Cfg.m_pTargetName : "");
	Msg.append(",\"partnerId\":" + (Cfg.m_PartnerId >= 0 ? std::to_string(Cfg.m_PartnerId) : std::string("null")));
	Msg.append(",\"partnerName\":");
	AppendJsonEscaped(Msg, Cfg.m_pPartnerName ? Cfg.m_pPartnerName : "");
	Msg.append(",\"partnerClan\":");
	AppendJsonEscaped(Msg, Cfg.m_pPartnerClan ? Cfg.m_pPartnerClan : "");
	Msg.append(",\"secondPartnerId\":" + (Cfg.m_SecondPartnerId >= 0 ? std::to_string(Cfg.m_SecondPartnerId) : std::string("null")));
	Msg.append(",\"secondPartnerName\":");
	AppendJsonEscaped(Msg, Cfg.m_pSecondPartnerName ? Cfg.m_pSecondPartnerName : "");
	Msg.append(",\"extraFriends\":");
	AppendJsonEscaped(Msg, Cfg.m_pExtraFriends ? Cfg.m_pExtraFriends : "");
	Msg.append(",\"extraWars\":");
	AppendJsonEscaped(Msg, Cfg.m_pExtraWars ? Cfg.m_pExtraWars : "");
	Msg.append(",\"name\":");
	AppendJsonEscaped(Msg, Cfg.m_pName ? Cfg.m_pName : "");
	Msg.append(",\"clan\":");
	AppendJsonEscaped(Msg, Cfg.m_pClan ? Cfg.m_pClan : "");
	Msg.append(",\"skin\":");
	AppendJsonEscaped(Msg, Cfg.m_pSkin ? Cfg.m_pSkin : "default");
	Msg.append(",\"host\":");
	AppendJsonEscaped(Msg, Cfg.m_pHost ? Cfg.m_pHost : "127.0.0.1");
	Msg.append(",\"port\":" + std::to_string(Cfg.m_Port));

	const int Slot = Cfg.m_Slot;
	const bool NewConfig = m_aLastCfgKey[Slot] != Msg;
	if(!NewConfig && m_aLastExperimental[Slot] == Cfg.m_Experimental && m_aLastFinishBlock[Slot] == Cfg.m_FinishBlock)
		return;
	if(NewConfig)
	{
		m_aLastCfgKey[Slot] = Msg;
		m_aActive[Slot] = Cfg.m_Active;
		if(Slot == 2 && !Cfg.m_Active)
			m_ThirdBotClientId = -1;
		if(Slot < NUM_DUMMIES)
		{
			m_aLatestInput[Slot] = SBridgeInput{};
			m_aKillRequested[Slot] = false;
			m_aPendingSay[Slot].clear();
		}
		++m_aRevision[Slot];
	}
	// Version and finish-block switches update the existing controller without dropping a held input.
	m_aLastExperimental[Slot] = Cfg.m_Experimental;
	m_aLastFinishBlock[Slot] = Cfg.m_FinishBlock;
	Msg.append(Cfg.m_Experimental ? ",\"experimental\":true" : ",\"experimental\":false");
	Msg.append(Cfg.m_FinishBlock ? ",\"finishBlock\":true" : ",\"finishBlock\":false");
	Msg.append(",\"revision\":" + std::to_string(m_aRevision[Slot]) + "}\n");
	SendLine(Msg);
}

bool CArgonAiNodeBridge::SendCommand(int Slot, const char *pCommand)
{
	if(!IsConnected() || Slot < 0 || Slot >= MAX_BOT_SLOTS || !m_aActive[Slot])
		return false;
	std::string Msg = "{\"type\":\"command\",\"slot\":" + std::to_string(Slot) + ",\"text\":";
	AppendJsonEscaped(Msg, pCommand);
	Msg.append("}\n");
	SendLine(Msg);
	return true;
}

bool CArgonAiNodeBridge::ConsumeReply(std::string &Out)
{
	if(m_ReplyQueue.empty())
		return false;
	Out = std::move(m_ReplyQueue.front());
	m_ReplyQueue.pop_front();
	return true;
}

bool CArgonAiNodeBridge::HasFreshInput(int Slot, int MaxAgeMs) const
{
	if(!m_Connected || !m_Ready || Slot < 0 || Slot >= NUM_DUMMIES)
		return false;
	const SBridgeInput &In = m_aLatestInput[Slot];
	if(!In.m_Valid)
		return false;
	int64_t AgeTicks = time_get() - In.m_RecvTime;
	int64_t MaxTicks = (time_freq() * (int64_t)MaxAgeMs) / 1000;
	return AgeTicks <= MaxTicks;
}

const SBridgeInput &CArgonAiNodeBridge::GetInput(int Slot) const
{
	static const SBridgeInput s_Empty;
	if(Slot < 0 || Slot >= NUM_DUMMIES)
		return s_Empty;
	return m_aLatestInput[Slot];
}

bool CArgonAiNodeBridge::ConsumeKillRequest(int Slot)
{
	if(Slot < 0 || Slot >= NUM_DUMMIES || !m_aKillRequested[Slot])
		return false;
	m_aKillRequested[Slot] = false;
	return true;
}

bool CArgonAiNodeBridge::ConsumeSayRequest(int Slot, std::string &OutText)
{
	if(Slot < 0 || Slot >= NUM_DUMMIES || m_aPendingSay[Slot].empty())
		return false;
	OutText = std::move(m_aPendingSay[Slot].front());
	m_aPendingSay[Slot].pop_front();
	return true;
}
