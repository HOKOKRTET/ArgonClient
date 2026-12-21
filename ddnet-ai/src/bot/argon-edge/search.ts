import { createRequire } from 'node:module';
import { performance } from 'node:perf_hooks';

import { HOOK_FLYING } from "../../core/characterCore.ts";
import { hazardField, type HazardField } from "../../plan/planner.ts";
import { restsInFreeze, touchesFreeze } from "../../plan/seal.ts";
import type { Collision } from "../../core/collision.ts";
import type { PlayerInput, TeeState } from "../../core/types.ts";
import type { Vec2 } from "../../core/vmath.ts";
import type { SimWorld } from "../../core/world.ts";

type NativeSearch = {
  create(width: number, height: number, layers: Uint8Array): object;
  evaluate(map: object, state: Int32Array, tape: Int32Array, out: Int32Array, threads: number): void;
};
type Candidate = { first: PlayerInput; fireLater: number; releaseOnFreeze?: boolean };
type Branch = { score: number; own: number; foe: number; myDead: boolean; sealed: boolean };
type Evaluation = { rank: number; worstSelf: number; worstFoe: number; anyDeath: boolean; branches: Branch[] };
type Snapshot = ReturnType<SimWorld["saveState"]>;

let addon: NativeSearch | null | undefined;
export function loadNativeSearch(): NativeSearch | null {
  if (addon === undefined) {
    const target = process.env.ARGON_EDGE_NATIVE || "./rollout.node";
    try { addon = createRequire(import.meta.url)(target) as NativeSearch; }
    catch { addon = null; }
  }
  return addon;
}
const HOLD = 3;
const TICKS = 22;
const MIN_GAIN = 12;
const Limit = 0x3fffffff;

const maps = new WeakMap<Collision, object>();
function mapOf(c: Collision, native: NativeSearch): object {
  let map = maps.get(c);
  if (map) return map;
  const n = c.width*c.height, slabs = new Uint8Array(4*n);
  slabs.set(c.tiles); slabs.set(c.tileFlags,n);
  if(c.frontIndex)slabs.set(c.frontIndex,2*n);
  if(c.frontFlags)slabs.set(c.frontFlags,3*n);
  map=native.create(c.width,c.height,slabs);
  maps.set(c,map);
  return map;
}
function dist(field: HazardField,p: Vec2): number {
  const x=Math.floor(p.x/32),y=Math.floor(p.y/32);
  if(x<0||y<0||x>=field.width||y>=field.height)return Limit;
  return field.dist[y*field.width+x];
}
function delta(from: Vec2,to: Vec2): Vec2 {
  return {x:Math.round(to.x-from.x)||0,y:Math.round(to.y-from.y)||0};
}
const sign=Math.sign;
const mask=63;
function release(fire: number){return (fire+(fire&1))&mask;}
function press(fire: number){return (fire+1+(fire&1))&mask;}
function startedPress(prev: number,next: number){return ((next-prev)&mask)>0 && (((next-prev)&mask)>1||(next&1)!==0);}
function pack(s: TeeState,e: TeeState): Int32Array {
  const b=new Int32Array(28);
  for (const [i,t] of [s,e].entries()) {
    b.set([t.pos.x,t.pos.y,Math.round(t.vel.x*256),Math.round(t.vel.y*256),t.jumped,t.jumpedTotal??0,
      t.direction,t.hookState,t.hookPos.x,t.hookPos.y,Math.round(t.hookDir.x*256),Math.round(t.hookDir.y*256),
      t.hookTick??0,+(t.hookedPlayer===(i?s:e).id)],14*i);
  }
  return b;
}

export const emptyEdgeStats=()=>({calls:0,gated:0,native:0,evaluated:0,timeLimited:0,changes:0,attackChanges:0,defenseChanges:0,deadlineMiss:0,extraCount:0,extraTotalMs:0,extraMaxMs:0});

export type EdgeStats = ReturnType<typeof emptyEdgeStats>;

function variant(stock: PlayerInput, options: Partial<PlayerInput> & {fireNow?: boolean; fireLater?: number}, prev: PlayerInput): Candidate {
  const { fireNow, fireLater=-1, ...keys }=options;
  const first={...stock,...keys};
  if(fireNow!==undefined)first.fire=fireNow?press(prev.fire):release(prev.fire);
  return {first,fireLater};
}

function shortlist(native: NativeSearch,world: SimWorld,s: TeeState,e: TeeState,stock: PlayerInput,variants: Candidate[],prev: PlayerInput): void {
  const specs=[];
  // The native shortlist only proposes extra directions. Finalists retain
  // the original shooting and timing semantics from the TypeScript simulator.
  for(const direction of [-1,0,1])for(const fire of [0,-1])for(const hook of [0,1]){
    specs.push({direction,hook,fire,tape:[direction,direction,-1,hook?0:24,24,fire,0]});
  }
  const output=new Int32Array(specs.length*9);
  native.evaluate(mapOf(world.collision,native),pack(s,e),Int32Array.from(specs.flatMap(x=>x.tape)),output,1);
  const ranking=specs.map((p,i)=>{
    const o=i*9;
    const unsealed=(output[o+1]>0&&output[o+8]===0)?(14*output[o+1]+40):0;
    const gain=18*output[o+1]-34*output[o]+4*output[o+2]-unsealed;
    return {p,gain};
  }).sort((a,b)=>b.gain-a.gain);
  if(ranking[0].gain<=0)return;
  for(const {p} of ranking.slice(0,2)){
    const aim=delta(s.pos,e.pos);
    variants.push(variant(stock,{direction:p.direction,hook:p.hook,targetX:aim.x||+(aim.y===0),targetY:aim.y,fireNow:p.fire===0,releaseOnFreeze:p.hook===1},prev));
  }
}

function rollout(sim: SimWorld,start: Snapshot,selfId: number,enemyId: number,candidate: Candidate,prev: PlayerInput,
  held: PlayerInput,known: readonly PlayerInput[] | null,response: number,field: HazardField,deadline: number): Branch | undefined {
  sim.restoreState(start);
  const cmd={...candidate.first}, enemy={...held};
  let me=sim.getTee(selfId), them=sim.getTee(enemyId);
  if (!me || !them) return undefined;
  let own=0, foe=0, hit=0, taken=0, myDead=false, theirDead=false;
  let hookEver=false, minGap=Limit, enemyGap=Limit, oldOwn=prev.fire, oldEnemy=held.fire;
  for(let t=0;t<TICKS;t++){
    if((t&3)===0&&performance.now()>deadline)return undefined;
    if(t>0){
      cmd.jump=0;
      if(t===candidate.fireLater&&them.alive&&!them.frozen&&Math.hypot(me.pos.x-them.pos.x,me.pos.y-them.pos.y)<62){
        const aim=delta(me.pos,them.pos);
        cmd.targetX=aim.x||+(aim.y===0);cmd.targetY=aim.y;
        cmd.fire=press(oldOwn);
      }else cmd.fire=release(oldOwn);
      if(t===HOLD){
        // Continue steering briefly then coast, keeping a live player hook.
        if(cmd.hook&&me.hookedPlayer!==enemyId&&me.hookState<=0)cmd.hook=0;
      }
      if(candidate.releaseOnFreeze&&them.frozen&&me.hookedPlayer===enemyId)cmd.hook=0;
      if(t===8)cmd.direction=0;
    }
    const ahead=known?.[t];
    if(ahead){
      Object.assign(enemy,ahead);
    }else if(response===0){
      Object.assign(enemy,held);
      enemy.fire=release(oldEnemy);
    }else{
      const a=delta(them.pos,me.pos), close=Math.hypot(a.x,a.y);
      const holding=them.hookedPlayer===selfId;
      const chase=response===1;
      enemy.direction=sign(chase?a.x:-a.x);
      enemy.hook=+(holding||(chase&&close<335&&close>35));
      enemy.jump=+(response===2&&t===Math.max(2,known?.length??0));
      enemy.targetX=a.x||+(a.y===0);
      enemy.targetY=a.y;
      enemy.fire=!me.frozen&&close<72&&(t===0||t===Math.max(1,known?.length??0)||t===11)?press(oldEnemy):release(oldEnemy);
    }
    sim.setInput(selfId,cmd); sim.setInput(enemyId,enemy);
    const events=sim.step();
    oldEnemy=enemy.fire; oldOwn=cmd.fire;
    me=sim.getTee(selfId);them=sim.getTee(enemyId);
    if(!me || !them) return undefined;
    if(!me.alive)myDead=true;
    if(!them.alive)theirDead=true;
    own+=+(myDead||me.frozen);
    foe+=+(theirDead||them.frozen);
    for(const event of events){
      if(event.kind!=='hammerHit')continue;
      if(event.from===selfId&&event.to===enemyId)hit++;
      if(event.from===enemyId&&event.to===selfId)taken++;
    }
    if(myDead||theirDead)break;
    hookEver||=me.hookedPlayer===enemyId;
    minGap=Math.min(minGap,dist(field,me.pos));enemyGap=Math.min(enemyGap,dist(field,them.pos));
  }
  // Reward genuine immobilisation that stays in freeze; penalise transient
  // 1-tile pulls/knocks that drag an enemy back out onto dry ground.
  const sealed=!them?.alive||Boolean(them?.frozen&&(touchesFreeze(sim.collision,them.pos.x,them.pos.y)||restsInFreeze(sim.collision,them.pos,them.vel)>0));
  const pulledOut=foe>0&&Boolean(them?.alive)&&!sealed;
  let score=pulledOut?foe*2-own*42+hit*3-taken*2-45:foe*(own?8:20)-own*42+hit*3-taken*2;
  if(myDead)score-=500;
  if(theirDead)score+=220;
  if(me?.frozen&&own>0)score-=45;
  if(them?.frozen&&own===0&&sealed)score+=30;
  if(own===0&&me?.alive&&them?.alive){
    const endDist=dist(field,me.pos);
    const coastDist=dist(field,{x:me.pos.x+3*me.vel.x,y:me.pos.y+3*me.vel.y});
    if(endDist<=1&&coastDist===0)score-=28;
    score+=Math.min(3,minGap)*1.2-Math.min(4,enemyGap)*0.5;
    score+=hookEver?2.5:0;
    score-=Math.min(350,Math.hypot(me.pos.x-them.pos.x,me.pos.y-them.pos.y))*0.035;
  }
  return { score, own, foe, myDead, sealed };
}
function compare(sim: SimWorld,start: Snapshot,s: TeeState,e: TeeState,v: Candidate,prev: PlayerInput,
  opp: PlayerInput,known: readonly PlayerInput[] | null,field: HazardField,deadline: number): Evaluation | undefined {
  const r: Branch[]=[];
  for (const response of [0,1,2]){
    const branch=rollout(sim,start,s.id,e.id,v,prev,opp,known,response,field,deadline);
    if(!branch)return undefined;
    r.push(branch);
  }
  return {
    rank:0.72*Math.min(...r.map(x=>x.score))+0.28*r.reduce((a,b)=>a+b.score,0)/r.length,
    worstSelf:Math.max(...r.map(x=>x.own)),
    worstFoe:Math.min(...r.map(x=>x.foe)),
    anyDeath:r.some(x=>x.myDead),branches:r
  };
}
export function refineEdgeInput(world: SimWorld,my: number,foe: number,prev: PlayerInput,opp: PlayerInput,
  stock: PlayerInput,known: readonly PlayerInput[] | null,telemetry: EdgeStats,
  native: NativeSearch | null,until: number,ignoreIds?: ReadonlySet<number>): PlayerInput {
  telemetry.calls++;
  const self=world.getTee(my);
  // Prioritize any third-party enemy actively hooking us or firing a hook right at us (any weapon).
  const hookThreat=self?.alive&&!self.frozen?world.allTees().find(x=>x.alive&&x.id!==my&&!x.frozen&&!ignoreIds?.has(x.id)&&x.hookedPlayer===my):undefined;
  const incomingThreat=hookThreat??(self?.alive&&!self.frozen?world.allTees().find(x=>{
    if(!x.alive||x.id===my||x.frozen||ignoreIds?.has(x.id)||x.hookState!==HOOK_FLYING)return false;
    const dx=self.pos.x-x.hookPos.x, dy=self.pos.y-x.hookPos.y;
    const d=Math.hypot(dx,dy);
    if(d>170)return false;
    const dl=Math.hypot(x.hookDir.x,x.hookDir.y);
    if(dl<1e-4)return false;
    const ux=x.hookDir.x/dl, uy=x.hookDir.y/dl;
    const along=dx*ux+dy*uy;
    return along>0 && Math.abs(dx*uy-dy*ux)<=44 && along/Math.max(1,d)>=0.65;
  }):undefined);
  const thirdPartyThreat=incomingThreat!==undefined&&incomingThreat.id!==foe;
  const enemy=incomingThreat??world.getTee(foe);
  if(!self?.alive||!enemy?.alive||self.frozen||self.activeWeapon!==0||
      world.collision.fng||world.collision.hasSwitch)
    return stock;
  const gap=Math.hypot(self.pos.x-enemy.pos.x,self.pos.y-enemy.pos.y);
  if(gap>335||performance.now()>until-1.5)return stock;
  if(enemy.frozen){
    const pullsOrHits=self.hookedPlayer===enemy.id||stock.hook!==0||(startedPress(prev.fire,stock.fire)&&gap<=74);
    if(!pullsOrHits)return stock;
    const field=hazardField(world.collision);
    const start=world.saveState();
    try{
      const drop: PlayerInput={...stock,hook:0,fire:startedPress(prev.fire,stock.fire)?release(prev.fire):stock.fire};
      if(drop.hook===stock.hook&&drop.fire===stock.fire)return stock;
      const stockEval=compare(world,start,self,enemy,{first:stock,fireLater:-1},prev,opp,known,field,until);
      const dropEval=compare(world,start,self,enemy,{first:drop,fireLater:-1},prev,opp,known,field,until);
      if(!stockEval||!dropEval||dropEval.anyDeath||dropEval.worstSelf>stockEval.worstSelf)return stock;
      const stockSealed=stockEval.branches.filter(b=>b.sealed).length;
      const dropSealed=dropEval.branches.filter(b=>b.sealed).length;
      if(dropSealed>stockSealed||(dropSealed===stockSealed&&dropSealed===dropEval.branches.length&&dropEval.worstFoe>=stockEval.worstFoe+2)){
        telemetry.changes++;
        return drop;
      }
    }finally{
      world.restoreState(start);
    }
    return stock;
  }
  const field=hazardField(world.collision);
  const here=dist(field,self.pos), there=dist(field,enemy.pos);
  const forecast=dist(field,{x:self.pos.x+5*self.vel.x,y:self.pos.y+5*self.vel.y});
  const held=self.hookedPlayer===enemy.id, pulled=enemy.hookedPlayer===self.id;
  if(Math.min(here,forecast)>2&&!pulled&&!thirdPartyThreat&&!(there<=3&&(held||gap<180)))return stock;
  telemetry.gated++;
  const started=performance.now();
  const start=world.saveState();
  const baseV={first:stock,fireLater:-1};
  let choice=baseV;
  try {
    const base=compare(world,start,self,enemy,baseV,prev,opp,known,field,until);
    if(!base){telemetry.timeLimited++;return stock;}
    let checked=base;
    const aim=delta(self.pos,enemy.pos), to=sign(aim.x);
    const left=dist(field,{x:self.pos.x-24,y:self.pos.y}),right=dist(field,{x:self.pos.x+24,y:self.pos.y});
    const away=left===right?-to:left>right?-1:1;
    const aimEnemy={targetX:aim.x||+(aim.y===0),targetY:aim.y};
    const shapes: Candidate[] = [];
    // Check whether releasing the rope and braking together can stop a fall.
    // Keep the grounded correction ahead of the jump in the search.
    if (held && base.worstSelf > 0 && Math.min(here, forecast) <= 2) {
      const brake = Math.abs(self.vel.x) >= 1 ? -sign(self.vel.x) : away;
      shapes.push(variant(stock, {direction:brake, jump:0, hook:0, fireNow:false}, prev));
      if (away !== brake)
        shapes.push(variant(stock, {direction:away, jump:0, hook:0, fireNow:false}, prev));
      shapes.push(variant(stock, {direction:brake, jump:1, hook:0, fireNow:false}, prev));
    }
    if(base.worstSelf>0||pulled||thirdPartyThreat||forecast<here){
      shapes.push(variant(stock,{direction:away,fireNow:false,fireLater:5},prev));
      shapes.push(variant(stock,{direction:away,hook:0,jump:1,fireNow:false},prev));
      shapes.push(variant(stock,{direction:0,hook:held?1:0,fireNow:false},prev));
      shapes.push(variant(stock,{direction:away,hook:0,fireNow:false},prev));
      if(pulled||thirdPartyThreat){
        // Resist third-party hook pulls: drop any hook on another target, ground-anchor away/down, or counter-hammer.
        const resist=to!==0?-to:away;
        shapes.push(variant(stock,{direction:resist,jump:0,hook:0,fireNow:false},prev));
        shapes.push(variant(stock,{direction:resist,jump:1,hook:0,fireNow:false},prev));
        shapes.push(variant(stock,{direction:resist,jump:0,hook:1,targetX:resist*220,targetY:140,fireNow:false},prev));
        shapes.push(variant(stock,{direction:resist,jump:0,hook:1,targetX:resist*80,targetY:240,fireNow:false},prev));
        shapes.push(variant(stock,{direction:resist,jump:1,hook:1,targetX:resist*220,targetY:-180,fireNow:false},prev));
        if(gap<=84){
          shapes.push(variant(stock,{...aimEnemy,direction:away,jump:0,hook:0,fireNow:true},prev));
          shapes.push(variant(stock,{...aimEnemy,direction:away,jump:1,hook:0,fireNow:true},prev));
          shapes.push(variant(stock,{...aimEnemy,direction:to,jump:0,hook:0,fireNow:true},prev));
        }
      }
      // Escape small freeze pockets: jump + ceiling/safe-wall hook away from freeze.
      shapes.push(variant(stock,{direction:away,jump:1,hook:1,targetX:away*200,targetY:-240,fireNow:false},prev));
      if(sign(aim.x)===away&&gap>42&&gap<335){
        shapes.push(variant(stock,{...aimEnemy,direction:away,jump:1,hook:1,fireNow:false},prev));
      }
    }
    if(native&&(base.worstSelf>0||there<=3)&&(gap<175||held)&&until-performance.now()>2){
      shortlist(native,world,self,enemy,stock,shapes,prev);
      telemetry.native++;
    }
    if(gap<=78&&(base.worstFoe<3||base.worstSelf>0||pulled)){
      shapes.push(variant(stock,{...aimEnemy,direction:away,fireNow:true},prev));
      shapes.push(variant(stock,{...aimEnemy,direction:away,jump:1,fireNow:true},prev));
      shapes.push(variant(stock,{...aimEnemy,direction:to,jump:0,fireNow:true},prev));
    }
    if(gap>52&&gap<=95&&there<=3){
      shapes.push(variant(stock,{...aimEnemy,direction:to,jump:0,fireNow:false,fireLater:2},prev));
      shapes.push(variant(stock,{...aimEnemy,direction:to,jump:1,fireNow:false,fireLater:3},prev));
    }
    if(held||there<=2){
      shapes.push(variant(stock,{direction:away,hook:0,fireNow:false},prev));
      shapes.push(variant(stock,{direction:0,hook:0,fireNow:false},prev));
    }
    if(held&&there<=3){
      shapes.push(variant(stock,{direction:away,hook:1,fireNow:false,fireLater:4,releaseOnFreeze:true},prev));
      shapes.push(variant(stock,{direction:away,hook:1,jump:1,fireNow:false,fireLater:4,releaseOnFreeze:true},prev));
      shapes.push(variant(stock,{direction:to,hook:1,fireNow:false,fireLater:3,releaseOnFreeze:true},prev));
      shapes.push(variant(stock,{direction:0,hook:0,fireNow:false,fireLater:3},prev));
    }
    if(!held&&there<=3&&gap>42&&gap<280){
      shapes.push(variant(stock,{...aimEnemy,direction:away,hook:1,fireNow:false,releaseOnFreeze:true},prev));
      shapes.push(variant(stock,{...aimEnemy,direction:away,hook:1,jump:1,fireNow:false,releaseOnFreeze:true},prev));
      shapes.push(variant(stock,{...aimEnemy,direction:away,hook:1,fireNow:false},prev));
    }
    const seen=new Set();
    for (const candidate of shapes){
      const x=candidate.first;
      const key=[x.direction,x.jump,x.hook,x.targetX,x.targetY,x.fire,candidate.fireLater].join();
      if(seen.has(key))continue;
      seen.add(key);
      // A delayed shot with no immediately different control would be
      // dropped by the caller, so do not count it as a new plan.
      if(x.direction===stock.direction&&x.jump===stock.jump&&x.hook===stock.hook&&x.targetX===stock.targetX&&x.targetY===stock.targetY&&x.fire===stock.fire)continue;
      const r=compare(world,start,self,enemy,candidate,prev,opp,known,field,until);
      if(!r){telemetry.timeLimited++;break;}
      telemetry.evaluated++;
      if(r.worstSelf>base.worstSelf||r.anyDeath&&!base.anyDeath||r.rank<base.rank+10||r.rank<=checked.rank)continue;
      const wins=r.branches.filter((x,i)=>x.foe>=base.branches[i].foe+3&&x.own===0).length;
      const saves=r.branches.filter((x,i)=>x.own+2<=base.branches[i].own).length;
      const safe=r.branches.every((x,i)=>x.own<=base.branches[i].own&&!x.myDead);
      // Require improvement under multiple replies OR clear safe freeze advantage without risking any self-freeze.
      if(!safe||(wins<2&&saves<2&&!(base.anyDeath&&!r.anyDeath)&&!(wins>=1&&r.worstFoe>=base.worstFoe&&r.rank>=base.rank+22)))continue;
      choice=candidate;
      checked=r;
    }
    if(choice!==baseV){
      const realDefense=checked.worstSelf<base.worstSelf||(base.anyDeath&&!checked.anyDeath);
      const realAttack=checked.worstFoe>base.worstFoe||(startedPress(prev.fire,choice.first.fire)&&checked.worstFoe>=base.worstFoe&&checked.rank>=base.rank+22);
      if(!realDefense&&!realAttack)return stock;
      telemetry.changes++;
      telemetry.attackChanges+=+realAttack;
      telemetry.defenseChanges+=+realDefense;
      return choice.first;
    }
    return stock;
  } finally {
    world.restoreState(start);
    const elapsed=performance.now()-started;
    telemetry.extraCount++;
    telemetry.extraTotalMs+=elapsed;
    telemetry.extraMaxMs=Math.max(telemetry.extraMaxMs,elapsed);
    telemetry.deadlineMiss+=+(performance.now()>until);
  }
}

export function primeEdgeSearch(collision: Collision, native: NativeSearch | null): void {
  if (collision.fng || collision.hasSwitch) return;
  hazardField(collision);
  if (native !== null) mapOf(collision,native);
}
