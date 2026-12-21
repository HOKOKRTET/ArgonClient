import { createRequire } from "node:module";
import type { PlayerInput } from "../core/types.ts";
import { EventEmitter } from "node:events";
import { appendFileSync, readdirSync, readFileSync, writeFileSync } from "node:fs";
import { createConnection } from "node:net";
import { isMainThread, parentPort, Worker, workerData } from "node:worker_threads";
import { dirname, join, resolve } from "node:path";
import { fileURLToPath } from "node:url";
import { parseArgs } from "node:util";
import { DdnetBot, PLANNER_BOLD } from "./bot.ts";
import { emptyEdgeStats, loadNativeSearch, primeEdgeSearch, refineEdgeInput } from "./argon-edge/search.ts";
import type { Collision } from "../core/collision.ts";
import { lowCpuWanted as enabled } from "./cpuLoad.ts";
import { raceSwitchOn } from "./raceSwitch.ts";
import { searchBudgetMs } from "./phone.ts";
import { OBS_SIZE } from "../env/obs.ts";
import { ACTION_SIZE } from "../env/action.ts";
import { RecurrentPolicy } from "../nn/gru.ts";
import type { BotConfig, TwClient, TwClientInfo, TwPlayerInfo, TwSnapshotUnpacker } from "./bot.ts";
import type { RawSnapItem, SnapCharacter, SnapDDNetCharacter, SnapLaser, SnapProjectile } from "./liveWorld.ts";
import { uuidInts } from "./liveWorld.ts";
import { Mlp } from "../nn/mlp.ts";
import type { PreInputMsg } from "./preInput.ts";

const ROOT_DIR = resolve(dirname(fileURLToPath(import.meta.url)), "../..");
const OPPONENT_NET_PATH = join(ROOT_DIR, "opponent.json");
const RUNS_DIR = process.env.ARGON_AI_RUNS_DIR || join(ROOT_DIR, "runs");
const BRIDGE_LOG_PATH = join(RUNS_DIR, "ipc-bridge.log");
function bridgeLog(msg: string): void {
  try {
    appendFileSync(BRIDGE_LOG_PATH, `[${new Date().toISOString()}] ${msg}\n`);
  } catch {
  }
}

// Use the same key state, aim and fire counter implementation as teeworlds.Client.
const Movement = createRequire(import.meta.url)("teeworlds/lib/components/movement.js").default as
  new () => TwClient["movement"] & { input: TwClient["input"] };

const STATE_OFFLINE = 0;
const STATE_ONLINE = 3;

const EX_PLAYER_TYPE_ID = 9001;
const EX_PROJECTILE_TYPE_ID = 9002;
const EX_LASER_TYPE_ID = 9003;
const EX_SWITCH_TYPE_ID = 9004;

const EX_PICKUP_TYPE_ID = 9005;

const UUID_DECLARATIONS: readonly RawSnapItem[] = [
  { type_id: 0, id: EX_PLAYER_TYPE_ID, data: uuidInts("player@netobj.ddnet.tw") },
  { type_id: 0, id: EX_PROJECTILE_TYPE_ID, data: uuidInts("ddnet-projectile@netobj.ddnet.tw") },
  { type_id: 0, id: EX_LASER_TYPE_ID, data: uuidInts("laser@netobj.ddnet.tw") },
  { type_id: 0, id: EX_PICKUP_TYPE_ID, data: uuidInts("pickup@netobj.ddnet.tw") },
  { type_id: 0, id: EX_SWITCH_TYPE_ID, data: uuidInts("switch-state@netobj.ddnet.tw") },
];

type WireCfgMsg = {
  type: "cfg";
  slot: number;
  active: boolean;
  revision?: number;
  ownId?: number;
  partnerClan?: string;
  strong?: boolean;
  experimental?: boolean;
  finishBlock?: boolean;
  wbMode?: "off" | "auto" | "left" | "right";
  targetName?: string;
  partnerId?: number | null;
  partnerName?: string;
  secondPartnerId?: number | null;
  secondPartnerName?: string;
  extraFriends?: string;
  extraWars?: string;
  name?: string;
  clan?: string;
  skin?: string;
  host?: string;
  port?: number;
};

type WireMapMsg = {
  type: "map";
  name: string;
  path?: string;
  b64?: string;
};

type WireSnapMsg = {
  type: "snap";
  slot: number;
  tick: number;
  ownId: number;
  gameInfoFlags2?: number;
  lead?: number;
  sent?: [number, number, number, number, number, number, number, number, number, number, number][];
  teams?: number[];
  tuneParams?: number[];
  hammerHits?: { x: number; y: number }[];
  preInputs?: PreInputMsg[];
  kills?: { killer_id: number; victim_id: number; weapon: number }[];
  clients: (TwClientInfo & { relation?: "friend" | "war" })[];
  players: TwPlayerInfo[];
  ddnetPlayers?: { id: number; flags: number; finishSec?: number; finishMs?: number }[];
  chars: SnapCharacter[];
  ddnetChars: ({ id: number } & SnapDDNetCharacter)[];
  projs?: SnapProjectile[];
  lasers?: SnapLaser[];
  exLasers?: { id: number; data: number[] }[];
  exProjs?: { id: number; data: number[] }[];
  pickups?: { id: number; data: number[] }[];
  switches?: { team: number; data: number[] }[];
};

type Command = { type: "command"; slot: number; text: string };
type MateInfo = { slot: number; id: number; name: string };
type MateSide = { id: number; side: "left" | "right"; fixed: boolean };
type Peer = { type: "side"; held: ReturnType<DdnetBot["wbSideHeld"]> } |
  { type: "sides"; sides: MateSide[] } |
  { type: "mates"; mates: MateInfo[] } |
  { type: "duo"; data: Parameters<DdnetBot["duoFromMate"]>[0] };
type BotMessage = WireCfgMsg | WireSnapMsg | Command | Peer | { type: "shutdown" };
type InboundMsg = WireCfgMsg | WireMapMsg | WireSnapMsg | Command | { type: "shutdown" };

class IpcSnapshotUnpacker extends EventEmitter implements TwSnapshotUnpacker {
  OwnID: number | undefined = undefined;
  AllObjCharacter: SnapCharacter[] = [];
  AllProjectiles: SnapProjectile[] = [];
  AllObjLaser: SnapLaser[] = [];
  AllObjExGameInfo: { m_Flags2?: number | null }[] = [];
  AllObjClientInfo: TwClientInfo[] = [];
  AllObjPlayerInfo: TwPlayerInfo[] = [];
  private ddnetChars = new Map<number, SnapDDNetCharacter>();
  private playerInfos = new Map<number, TwPlayerInfo>();
  private relations = new Map<number, "friend" | "war">();

  liveRelation(id: number): "friend" | "war" | undefined {
    return this.relations.get(id);
  }

  updateFromWire(msg: WireSnapMsg): void {
    this.OwnID = msg.ownId;
    this.AllObjCharacter = msg.chars;
    this.AllProjectiles = msg.projs ?? [];
    this.AllObjLaser = msg.lasers ?? [];
    this.AllObjExGameInfo = msg.gameInfoFlags2 !== undefined ? [{ m_Flags2: msg.gameInfoFlags2 }] : [];
    this.AllObjClientInfo = msg.clients;
    this.relations.clear();
    for (const c of msg.clients) if (c.relation) this.relations.set(c.id, c.relation);
    this.AllObjPlayerInfo = msg.players.map((p) => ({ ...p, local: Number(p.client_id === msg.ownId) }));

    this.ddnetChars.clear();
    for (const d of msg.ddnetChars) this.ddnetChars.set(d.id, d);

    this.playerInfos.clear();
    for (const p of this.AllObjPlayerInfo) this.playerInfos.set(p.client_id, p);
  }

  getObjExDDNetCharacter(id: number): SnapDDNetCharacter | undefined {
    return this.ddnetChars.get(id);
  }

  getObjPlayerInfo(id: number): TwPlayerInfo | undefined {
    return this.playerInfos.get(id);
  }
}

class IpcTwClient extends EventEmitter implements TwClient {
  State = STATE_OFFLINE;
  readonly SnapshotUnpacker = new IpcSnapshotUnpacker();
  currentSnapshotGameTick = 0;
  rawSnapUnpacker: { deltas: RawSnapItem[] } = { deltas: [] };
  map: { mapBuffer?: Buffer; map_name?: string; downloading?: boolean; crc?: number } | undefined = undefined;
  lastMapDetails: { map_name: string } | undefined = undefined;

  readonly movement = new Movement();
  readonly input = this.movement.input;
  scheduledLead?: number;
  scheduledInputs?: { tick: number; input: PlayerInput }[];
  modeProvider?: () => string;

  readonly game = {
    Say: (message: string, team = false): void => {
      const text = message.trim().toLowerCase();
      if (text === "/showall 1" || text === "/kill") {
        this.emitOut({ type: "say", slot: this.slot, text, team });
      }
    },
    SetTeam: (): void => {},
    Kill: (): void => {
      this.emitOut({ type: "kill", slot: this.slot });
    },
    Vote: (): void => {},
    CallVoteOption: (): void => {},
    Emote: (emoticon: number): void => {
      this.emitOut({ type: "emote", slot: this.slot, id: emoticon });
    },
  };

  private readonly slot: number;
  private readonly emitOut: (obj: unknown) => void;
  private lastMapHash = "";

  constructor(slot: number, emitOut: (obj: unknown) => void) {
    super();
    this.slot = slot;
    this.emitOut = emitOut;
  }

  connect(): Promise<void> {
    this.State = STATE_ONLINE;
    queueMicrotask(() => {
      this.emit("connected");
      // onConnected already loads client.map. A second map_change resets the controller.
    });
    return Promise.resolve();
  }

  Disconnect(): Promise<void> {
    this.State = STATE_OFFLINE;
    this.emit("disconnect", "bridge stop", false);
    return Promise.resolve();
  }

  sendInput(): void {
    this.emitOut({
      type: "input",
      slot: this.slot,
      mode: this.modeProvider?.() ?? "fight",
      tick: this.currentSnapshotGameTick,
      input: {
        dir: this.input.m_Direction,
        jump: this.input.m_Jump,
        fire: this.input.m_Fire & 63,
        hook: this.input.m_Hook,
        tx: this.input.m_TargetX | 0,
        ty: this.input.m_TargetY | 0,
        weapon: this.input.m_WantedWeapon,
        flags: this.input.m_PlayerFlags,
      },
    });
  }

  applyMap(name: string, buf: Buffer): void {
    const hash = `${name}:${buf.length}`;
    if (hash === this.lastMapHash) return;
    this.lastMapHash = hash;
    this.map = { map_name: name, mapBuffer: buf, downloading: false };
    this.lastMapDetails = { map_name: name };
    if (this.State === STATE_ONLINE) this.emit("map_change", { map_name: name });
  }

  pushSnapshot(msg: WireSnapMsg): void {
    this.currentSnapshotGameTick = msg.tick;
    this.scheduledLead = msg.lead;
    this.scheduledInputs = msg.sent?.map(([tick, direction, targetX, targetY, jump, fire, hook, playerFlags, wantedWeapon, nextWeapon, prevWeapon]) =>
      ({ tick, input: { direction, targetX, targetY, jump, fire, hook, playerFlags, wantedWeapon, nextWeapon, prevWeapon } }));
    if (msg.tuneParams !== undefined) this.emit("tune_params", msg.tuneParams);
    if (msg.teams !== undefined) this.emit("teams", msg.teams);
    if (msg.preInputs !== undefined) {
      for (const p of msg.preInputs) this.emit("pre_input", p);
    }
    if (msg.kills !== undefined) {
      for (const k of msg.kills) this.emit("kill", k);
    }

    this.SnapshotUnpacker.updateFromWire(msg);
    const deltas: RawSnapItem[] = [...UUID_DECLARATIONS];
    if (msg.ddnetPlayers !== undefined) {
      for (const dp of msg.ddnetPlayers) {
        deltas.push({
          type_id: EX_PLAYER_TYPE_ID,
          id: dp.id,
          data: [dp.flags, 0, dp.finishSec ?? -1, dp.finishMs ?? 0],
        });
      }
    }
    if (msg.exProjs !== undefined) {
      for (const ep of msg.exProjs) deltas.push({ type_id: EX_PROJECTILE_TYPE_ID, id: ep.id, data: ep.data });
    }
    if (msg.exLasers !== undefined) {
      for (const el of msg.exLasers) deltas.push({ type_id: EX_LASER_TYPE_ID, id: el.id, data: el.data });
    }
    for (const p of msg.pickups ?? []) deltas.push({ type_id: EX_PICKUP_TYPE_ID, id: p.id, data: p.data });
    if (msg.switches !== undefined) {
      for (const sw of msg.switches) deltas.push({ type_id: EX_SWITCH_TYPE_ID, id: sw.team, data: sw.data });
    }
    this.rawSnapUnpacker.deltas = deltas;

    if (msg.hammerHits !== undefined) {
      for (const h of msg.hammerHits) this.SnapshotUnpacker.emit("hammerhit", { common: { x: h.x, y: h.y } });
    }
    this.emit("snapshot", []);
  }
}

// Same model locations and input/output sizes as findPolicies in start.mjs.
// A missing or incompatible checkpoint must leave the normal planner available.
function localPolicy(): RecurrentPolicy | undefined {
  for (const dir of [ROOT_DIR, RUNS_DIR]) {
    let entries;
    try {
      entries = readdirSync(dir, { withFileTypes: true });
    } catch {
      continue;
    }
    for (const entry of entries) {
      const path = join(dir, entry.name);
      const files = entry.isDirectory() ? [join(path, "best.json"), join(path, "latest.json")] :
        entry.isFile() && entry.name.endsWith(".json") && !["settings.json", "package.json", "package-lock.json", "opponent.json"].includes(entry.name) ? [path] : [];
      for (const file of files) {
        try {
          const parsed = JSON.parse(readFileSync(file, "utf8"));
          if (parsed?.shape?.inputs === OBS_SIZE && parsed.shape.outputs === ACTION_SIZE && parsed.params !== undefined)
            return RecurrentPolicy.fromJSON(parsed);
        } catch {
          // Training directories may contain only one of best.json and latest.json.
        }
      }
    }
  }
  return undefined;
}

// Match start.mjs gameplay options, leaving Argon in charge of connections and chat.
function gameplaySettings(): Partial<BotConfig> {
  let saved: Record<string, unknown> = {};
  try {
    saved = JSON.parse(readFileSync(join(ROOT_DIR, "settings.json"), "utf8")) ?? {};
  } catch {
    // Missing settings use the launcher's defaults.
  }
  const path = String(saved.pathfind).toLowerCase();
  const pathfind = path === "on" || path === "off" || path === "all" || path === "table" ? path : undefined;
  const policy = localPolicy();
  return {
    policy,
    planner: saved.brain !== "scripted" && !(saved.brain === "net" && policy),
    scripted: saved.brain === "scripted",
    plannerCfg: saved.brain === "bold" ? PLANNER_BOLD : undefined,
    humanlike: raceSwitchOn(saved.humanlike),
    preInput: saved.preinput === "on" || saved.preinput === true ? true :
      saved.preinput === "off" || saved.preinput === false ? false : undefined,
    pathfind,
    lowCpu: enabled(saved.lowCpu),
    edgeSkip: enabled(saved.edgeSkip),
    keepSide: enabled(saved.keepSide),
    hallRopeGate: enabled(saved.hallRopeGate),
    weakWarmShift: enabled(saved.weakWarmShift),
    adaptiveSearch: enabled(saved.adaptiveSearch),
    wbSideRetry: enabled(saved.wbSideRetry),
    lagParity: enabled(saved.lagParity),
    inputClock: enabled(saved.inputClock),
    liveClock: enabled(saved.liveClock),
    soloTour: enabled(saved.soloTour),
    soloStart: enabled(saved.soloStart),
    mapBest: enabled(saved.mapBest),
    duoCoop: enabled(saved.duoCoop),
    gores: raceSwitchOn(saved.goresMode) ? undefined : false,
    soloSearchBudgetMs: searchBudgetMs(false, saved),
    ddrace: raceSwitchOn(saved.ddrace),
    soloRace: raceSwitchOn(saved.soloRace),
    duoLead: typeof saved.duoLead === "string" || typeof saved.duoLead === "number" ? saved.duoLead : undefined,
    duoMainRole: typeof saved.duoMainRole === "string" ? saved.duoMainRole : undefined,
    ddraceTeamLock: raceSwitchOn(saved.ddraceTeamLock) ? undefined : false,
  };
}

function opponentNet(): Mlp | null {
  try {
    return Mlp.fromJSON(JSON.parse(readFileSync(OPPONENT_NET_PATH, "utf8")));
  } catch {
    bridgeLog("opponent.json not loaded, using default opponent prediction");
    return null;
  }
}

const GAME_COMMANDS = new Set(("version mode goto go stop target target1 brain try stats low edgeskip keepside hallgate lagparity " +
  "inputclock wbretry weakwarm adaptive mapbest duocoop gores ddrace solorace searchlimit preinput pathfind " +
  "humanlike strong finish war friend ignore clanwar clanfriend home wb duel style where clip orderclip").split(" "));

type Startup = { cfg: WireCfgMsg; map?: { name: string; bytes: Uint8Array } };

function runSlot({ cfg, map }: Startup): void {
  const port = parentPort!;
  const slot = cfg.slot;
  const directUdp = slot === 2;
  const second = slot === 1;
  const dir = join(RUNS_DIR, directUdp ? "bot3" : second ? "dummy" : "");
  const client = directUdp
    ? null
    : new IpcTwClient(slot, (obj) => {
        port.postMessage({ ...(obj as object), revision: cfg.revision, ownId: cfg.ownId });
      });
  if (client && map) {
    client.applyMap(map.name, Buffer.from(map.bytes.buffer, map.bytes.byteOffset, map.bytes.byteLength));
  }
  const bot = new DdnetBot({
    ...gameplaySettings(),
    host: cfg.host ?? "127.0.0.1",
    port: cfg.port ?? 8303,
    name: cfg.name || (directUdp ? "ArgonBot3" : second ? "Dummy" : "Main"),
    clan: cfg.clan ?? "",
    skin: cfg.skin || "default",
    second: second || directUdp,
    strong: cfg.strong ?? true,
    inputTiming: false,
    emotes: false,
    announce: false,
    solveChat: false,
    chat: false,
    netWatch: directUdp,
    autoServer: false,
    reconnect: directUdp,
    verbose: false,
    opponentDirNet: opponentNet(),
    routesDir: join(RUNS_DIR, "routes"),
    goresDir: join(RUNS_DIR, "routes", "gores"),
    goresPolish: !second && !directUdp,
    memoryDir: join(dir, "memory"),
    relationsFile: join(dir, "relations.json"),
    clipDir: join(dir, "clips"),
    mapDir: join(ROOT_DIR, "maps"),
    ...(client ? { clientFactory: () => client } : {}),
  });
  if (client) client.modeProvider = () => bot.status().mode;

  let edgeStats = emptyEdgeStats();
  let native: ReturnType<typeof loadNativeSearch> = null;
  let primedCollision: Collision | undefined;
  let pendingCollision: Collision | undefined;
  let edgeFailed = false;
  const versionName = () => !cfg.experimental ? "Stable" : edgeFailed ? "Experimental (stable fallback)" :
    native ? "Experimental (C++ / TypeScript)" : "Experimental (TypeScript)";

  function configureVersion(experimental: boolean): void {
    edgeStats = emptyEdgeStats();
    edgeFailed = false;
    bot.refineCombatInput = undefined;
    if (!experimental) return;
    native = loadNativeSearch();
    const fail = (err: unknown) => {
      edgeFailed = true;
      bot.refineCombatInput = undefined;
      bridgeLog("[slot " + slot + "] Experimental fallback: " + String(err));
    };
    bot.refineCombatInput = (world, own, foe, previous, opponent, chosen, known, started, ignoreIds) => {
      const collision = world.collision;
      if (collision.fng || collision.hasSwitch) return chosen;
      if (primedCollision !== collision) {
        if (pendingCollision !== collision) {
          pendingCollision = collision;
          setImmediate(() => {
            if (pendingCollision !== collision) return;
            pendingCollision = undefined;
            if (!cfg.experimental || edgeFailed) return;
            try {
              primeEdgeSearch(collision, native);
              primedCollision = collision;
            } catch (err) {
              fail(err);
            }
          });
        }
        return chosen;
      }
      try {
        return refineEdgeInput(world, own, foe, previous, opponent, chosen, known, edgeStats,
          native, Math.min(started + 24, performance.now() + 6), ignoreIds);
      } catch (err) {
        fail(err);
        return chosen;
      }
    };
  }

  let peerMates: MateInfo[] = [];
  let lastMatesKey = "";
  let lastSelfId = -1;
  function currentSelfId(): number {
    if (directUdp) return bot.ownClientId();
    return cfg.ownId !== undefined && cfg.ownId >= 0 ? cfg.ownId : bot.ownClientId();
  }
  function syncMates(): void {
    const selfId = currentSelfId();
    const byId = new Map<number, string>();
    const add = (id: number | null | undefined, name?: string) => {
      if (typeof id !== "number" || !Number.isInteger(id) || id < 0 || id === selfId) return;
      const clean = (name ?? "").trim();
      if (!byId.has(id) || clean !== "") byId.set(id, clean);
    };
    add(cfg.partnerId, cfg.partnerName);
    add(cfg.secondPartnerId, cfg.secondPartnerName);
    for (const m of peerMates) {
      if (m.slot === slot) continue;
      add(m.id, m.name);
    }
    const list = [...byId.entries()].sort((a, b) => a[0] - b[0]).map(([id, name]) => ({ id, name }));
    const key = list.map((m) => `${m.id}:${m.name}`).join(",");
    if (key === lastMatesKey) return;
    lastMatesKey = key;
    bot.setExtraPartners(list);
    bridgeLog(`[slot ${slot}] mates=${key || "-"}`);
  }

  function parseLines(raw?: string): string[] {
    if (!raw) return [];
    const out: string[] = [];
    for (const line of raw.split(/\r?\n/)) {
      const s = line.trim();
      if (s) out.push(s);
    }
    return out;
  }

  function configure(next: WireCfgMsg, initial = false): void {
    if (initial || cfg.strong !== next.strong) bot.setStrong(next.strong ?? true);
    if (initial || cfg.finishBlock !== next.finishBlock) bot.setFinishTarget(next.finishBlock ?? false);
    if (initial || cfg.wbMode !== next.wbMode) bot.handleConsole("!wb " + (next.wbMode ?? "off"));
    if (initial || cfg.partnerId !== next.partnerId || cfg.partnerName !== next.partnerName || cfg.partnerClan !== next.partnerClan) {
      bot.setPartnerId(next.partnerId ?? null);
      bot.setPartnerName(next.partnerName ?? "", next.partnerClan);
      if (next.partnerName && (next.partnerId != null || directUdp)) bot.setTeammate(next.partnerName);
    }
    if (directUdp && (initial || cfg.extraFriends !== next.extraFriends || cfg.extraWars !== next.extraWars)) {
      bot.setLiveRelations(parseLines(next.extraFriends), parseLines(next.extraWars));
    }
    // "!target off" pins the literal nickname "off". Only "-" or an empty argument clears it.
    if (initial || cfg.targetName !== next.targetName) bot.handleConsole("!target " + (next.targetName?.trim() || "-"));
    const versionChanged = initial || !!cfg.experimental !== !!next.experimental;
    const matesChanged = initial || cfg.ownId !== next.ownId || cfg.partnerId !== next.partnerId || cfg.partnerName !== next.partnerName ||
      cfg.secondPartnerId !== next.secondPartnerId || cfg.secondPartnerName !== next.secondPartnerName;
    cfg = next;
    if (matesChanged) syncMates();
    if (versionChanged) {
      configureVersion(!!cfg.experimental);
      bridgeLog("[slot " + slot + "] version=" + versionName());
    }
  }

  bot.onDuo = (data) => port.postMessage({ type: "duo", data });
  bot.onCaughtError = (err) => bridgeLog("[slot " + slot + "] " + String(err));
  bot.onOutput((line) => {
    if (line.kind === "event") bridgeLog("[slot " + slot + "] " + line.text);
  });
  configure(cfg, true);
  let lastLog = -1;
  let heldSide = "";
  let lastTune = "";
  let lastTeams = "";
  const udpTimer = directUdp
    ? setInterval(() => {
        const id = bot.ownClientId();
        if (id !== lastSelfId) {
          lastSelfId = id;
          port.postMessage({ type: "self", ownId: id, name: cfg.name || "ArgonBot3" });
          syncMates();
          bridgeLog(`[slot ${slot}] ownId=${id}`);
        }
        const held = bot.wbSideHeld();
        const side = JSON.stringify(held);
        if (side !== heldSide) {
          heldSide = side;
          port.postMessage({ type: "side", held });
        }
      }, 100)
    : null;
  const reply = (text: string) => port.postMessage({ type: "reply", slot, text: text.slice(0, 1024) });
  void bot.start().catch((err) => {
    bridgeLog("slot start error: " + String(err));
    process.exit(1);
  });
  port.on("message", (msg: BotMessage) => {
    switch (msg.type) {
      case "shutdown":
        if (udpTimer) clearInterval(udpTimer);
        void bot.stop().finally(() => process.exit(0));
        break;
      case "cfg":
        configure(msg);
        break;
      case "command": {
        const text = msg.text.trim().replace(/^!/, "").replace(/^target\s+off$/i, "target -");
        const cmd = text.split(/\s+/, 1)[0].toLowerCase();
        if (cmd === "version") {
          const mean = edgeStats.extraTotalMs / Math.max(1, edgeStats.extraCount);
          reply(versionName() + (cfg.experimental ?
            ` | combat=${edgeStats.calls}, near edge=${edgeStats.gated}, C++=${edgeStats.native}, changes=${edgeStats.changes}, extra mean=${mean.toFixed(2)}ms` : ""));
          break;
        }
        if (!GAME_COMMANDS.has(cmd)) {
          reply(Array.from(GAME_COMMANDS).join(" "));
          break;
        }
        try {
          const response = bot.handleConsole("!" + text);
          // A manual pin supersedes an unfinished return to WB. Otherwise
          // updateChase waits for the old goto to finish before pursuing the tee.
          if ((cmd === "target" || cmd === "target1") && response.startsWith("target set to") && bot.status().mode === "goto")
            bot.handleConsole("!mode fight");
          reply(response);
        } catch (err) {
          reply(String(err));
        }
        break;
      }
      case "duo":
        bot.duoFromMate(msg.data);
        break;
      case "side":
        bot.setPartnerWbSide(msg.held?.side ?? null, msg.held?.fixed ?? false);
        break;
      case "sides":
        bot.setPartnerWbSides(msg.sides);
        break;
      case "mates":
        peerMates = msg.mates;
        syncMates();
        break;
      case "snap": {
        if (!client) break;
        if (cfg.ownId !== undefined && cfg.ownId !== msg.ownId) return;
        // Match event-driven server updates, including the transition back to team zero.
        const tune = msg.tuneParams?.join(",");
        if (tune === lastTune) delete msg.tuneParams;
        else if (tune !== undefined) lastTune = tune;
        const teams = msg.teams?.join(",");
        if (teams === lastTeams) delete msg.teams;
        else if (teams !== undefined) lastTeams = teams;
        const bAny = bot as any;
        if (cfg.experimental && bAny.wbWalk && bAny.nav?.goal) {
          const meSnap = msg.chars.find((c) => c.client_id === msg.ownId)?.character_core;
          const meDd = msg.ddnetChars?.find((d) => d.id === msg.ownId);
          const selfFrz = meDd ? (meDd.m_FreezeEnd === -1 || meDd.m_FreezeEnd > msg.tick) : false;
          const goal = bAny.nav.goal as { tx: number; ty: number };
          if (meSnap && !selfFrz && Math.abs(meSnap.x / 32 - goal.tx) <= 22 && Math.abs(meSnap.y / 32 - goal.ty) <= 10) {
            const friendIds = new Set<number>(msg.clients.filter((c) => c.relation === "friend").map((c) => c.id));
            if (cfg.partnerId != null) friendIds.add(cfg.partnerId);
            const enemyClose = msg.chars.some((c) => {
              if (c.client_id === msg.ownId || friendIds.has(c.client_id)) return false;
              const dd = msg.ddnetChars?.find((d) => d.id === c.client_id);
              if (dd && (dd.m_FreezeEnd === -1 || dd.m_FreezeEnd > msg.tick)) return false;
              const cc = c.character_core;
              return cc.hooked_player === msg.ownId || (Math.hypot(cc.x - meSnap.x, cc.y - meSnap.y) <= 280 && Math.abs(cc.y - meSnap.y) <= 180);
            });
            if (enemyClose) {
              bot.handleConsole("!go");
              bridgeLog("[slot " + slot + " tick " + msg.tick + "] wb-hall combat switch -> !go");
            }
          }
        }
        client.pushSnapshot(msg);
        const held = bot.wbSideHeld();
        const side = JSON.stringify(held);
        if (side !== heldSide) {
          heldSide = side;
          port.postMessage({ type: "side", held });
        }
        if (lastLog < 0 || msg.tick < lastLog || msg.tick - lastLog >= 100) {
          const st = bot.status();
          const me = msg.chars.find((c) => c.client_id === msg.ownId)?.character_core;
          bridgeLog("[slot " + slot + " tick " + msg.tick + " own " + msg.ownId + "] mode=" + st.mode +
            " wb=" + st.wb + " target=" + st.targetName + " pin=" + bot.heldTargetName +
            " visible=" + msg.chars.length + " self=" + !!me +
            " tile=" + (me ? Math.floor(me.x / 32) + "," + Math.floor(me.y / 32) : "-") +
            " lead=" + msg.lead + " lastSent=" + msg.sent?.at(-1)?.[0] +
            " hitsRequested=" + bot.stats.hammerFires + " hooks=" + bot.stats.hooksFired + " errors=" + bot.stats.errors +
            (cfg.experimental ? ` edge=${edgeStats.calls}/${edgeStats.gated}/${edgeStats.native}/${edgeStats.changes}(a=${edgeStats.attackChanges},d=${edgeStats.defenseChanges})` : ""));
          lastLog = msg.tick;
        }
        break;
      }
    }
  });
}

// A strong search on one tee must not block the other tee or socket reads.
function main(): void {
  const { values } = parseArgs({ options: { port: { type: "string" } }, strict: true });
  const port = Number(values.port);
  if (!Number.isInteger(port) || port <= 0 || port > 65535) process.exit(2);
  try { writeFileSync(BRIDGE_LOG_PATH, ""); } catch {}
  const sock = createConnection({ host: "127.0.0.1", port }, () => {
    sock.setNoDelay(true);
    sock.write('{"type":"ready"}\n');
  });
  type Slot = { worker: Worker; cfg: WireCfgMsg; ownId: number; held: ReturnType<DdnetBot["wbSideHeld"]> };
  const slots = new Map<number, Slot>();
  let map: Startup["map"] | undefined;
  function broadcastMates(): void {
    const mates: MateInfo[] = [];
    for (const [s, entry] of slots) {
      if (entry.ownId >= 0) mates.push({ slot: s, id: entry.ownId, name: entry.cfg.name || "" });
    }
    for (const entry of slots.values()) entry.worker.postMessage({ type: "mates", mates });
  }
  function broadcastSides(): void {
    for (const [s, target] of slots) {
      const sides: MateSide[] = [];
      for (const [otherSlot, entry] of slots) {
        if (otherSlot === s || entry.ownId < 0 || entry.held === null) continue;
        sides.push({ id: entry.ownId, side: entry.held.side, fixed: entry.held.fixed });
      }
      target.worker.postMessage({ type: "sides", sides });
    }
  }
  function emitThirdSlotId(ownId: number): void {
    if (!sock.destroyed) sock.write(JSON.stringify({ type: "slot_id", slot: 2, ownId }) + "\n");
  }
  function stop(slot: number): void {
    const entry = slots.get(slot);
    if (!entry) return;
    slots.delete(slot);
    if (slot === 2) emitThirdSlotId(-1);
    broadcastMates();
    broadcastSides();
    entry.worker.postMessage({ type: "shutdown" });
    const timer = setTimeout(() => void entry.worker.terminate(), 1000);
    entry.worker.once("exit", () => clearTimeout(timer));
  }
  let closing = false;
  function shutdown(): void {
    if (closing) return;
    closing = true;
    sock.destroy();
    for (const slot of slots.keys()) stop(slot);
  }
  function configure(cfg: WireCfgMsg): void {
    const { slot } = cfg;
    // Hard cap at 3 players per IP: slot 0 (Main), slot 1 (Dummy), slot 2 (3rd Bot UDP).
    if (slot < 0 || slot > 2) return;
    const directUdp = slot === 2;
    if (!cfg.active || (!directUdp && !map)) return stop(slot);
    const old = slots.get(slot);
    const sameIdentity = directUdp
      ? old && old.cfg.host === cfg.host && old.cfg.port === cfg.port &&
          old.cfg.name === cfg.name && old.cfg.clan === cfg.clan && old.cfg.skin === cfg.skin
      : old && old.cfg.ownId === cfg.ownId && old.cfg.name === cfg.name &&
          old.cfg.partnerName === cfg.partnerName && old.cfg.partnerId === cfg.partnerId;
    if (sameIdentity) {
      old.cfg = cfg;
      if (!directUdp && cfg.ownId !== undefined) old.ownId = cfg.ownId;
      old.worker.postMessage(cfg);
      return;
    }
    stop(slot);
    const worker = new Worker(new URL(import.meta.url), { workerData: { cfg, map: directUdp ? undefined : map } });
    const initOwnId = !directUdp && cfg.ownId !== undefined && cfg.ownId >= 0 ? cfg.ownId : -1;
    const entry: Slot = { worker, cfg, ownId: initOwnId, held: null };
    slots.set(slot, entry);
    broadcastMates();
    broadcastSides();
    worker.on("message", (msg) => {
      if (slots.get(slot) !== entry) return;
      if (msg.type === "self") {
        entry.ownId = typeof msg.ownId === "number" ? msg.ownId : -1;
        if (slot === 2) emitThirdSlotId(entry.ownId);
        broadcastMates();
        broadcastSides();
      } else if (msg.type === "side") {
        entry.held = msg.held;
        broadcastSides();
      } else if (msg.type === "duo") {
        if (!directUdp) slots.get(1 - slot)?.worker.postMessage(msg);
      } else if (!sock.destroyed) sock.write(JSON.stringify(msg) + "\n");
    });
    worker.on("error", (err) => bridgeLog("slot " + slot + " error: " + String(err)));
    worker.on("exit", () => {
      if (slots.get(slot) === entry) {
        if (directUdp) {
          slots.delete(slot);
          emitThirdSlotId(-1);
          broadcastMates();
          broadcastSides();
        } else shutdown(); // Argon restarts and resends map and configuration.
      }
    });
  }

  sock.setEncoding("utf8");
  let buf = "";
  sock.on("data", (chunk: string) => {
    buf += chunk;
    for (;;) {
      const nl = buf.indexOf("\n");
      if (nl < 0) break;
      const line = buf.slice(0, nl);
      buf = buf.slice(nl + 1);
      let msg: InboundMsg;
      try { msg = JSON.parse(line); } catch { continue; }
      if (msg.type === "shutdown") return shutdown();
      if (msg.type === "map") {
        try {
          const bytes = msg.b64 ? Buffer.from(msg.b64, "base64") : readFileSync(msg.path!);
          if (!bytes.length) throw new Error("empty map");
          map = { name: msg.name, bytes };
          bridgeLog("map=" + msg.name + " bytes=" + bytes.length);
        } catch (err) {
          bridgeLog("map error: " + String(err));
          return shutdown();
        }
      } else if (msg.type === "cfg") configure(msg);
      else if (msg.type === "snap" || msg.type === "command") slots.get(msg.slot)?.worker.postMessage(msg);
    }
  });
  sock.on("close", shutdown);
  sock.on("error", shutdown);
  process.on("SIGINT", shutdown);
  process.on("SIGTERM", shutdown);
}

if (isMainThread) main();
else runSlot(workerData);
