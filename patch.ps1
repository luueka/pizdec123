# run: powershell -ExecutionPolicy Bypass -File patch.ps1
$ErrorActionPreference = 'Stop'
Set-Location $PSScriptRoot
$script:files = @{}
$script:bad = @()
function N($s) { $s.Replace("`r`n", "`n") }
function Load($f) { if (-not $files[$f]) { $files[$f] = N ([IO.File]::ReadAllText("$PSScriptRoot\$f")) } }
function Rep($f, $old, $new) {
    Load $f; $old = N $old
    if (-not $files[$f].Contains($old)) { $script:bad += "${f}: $old"; return }
    $files[$f] = $files[$f].Replace($old, (N $new))
}
function Cut($f, $from, $to, $new) {
    Load $f
    $a = $files[$f].IndexOf($from); $b = $files[$f].IndexOf($to)
    if ($a -lt 0 -or $b -le $a) { $script:bad += "${f}: $from"; return }
    $files[$f] = $files[$f].Substring(0, $a) + (N $new) + "`n`n" + $files[$f].Substring($b)
}

foreach ($f in 'editor.h','lights.h','particles.h') {
    Rep $f 'if (IsKeyPressed(KEY_DELETE) || IsKeyPressed(KEY_BACKSPACE))' 'if (IsKeyPressed(KEY_X))'
}
Rep 'editor.h' 'Del remove' 'X remove'
Rep 'lights.h' 'uniform vec3 camPos;' 'uniform vec3 camPos; uniform int smoothMode;'
Rep 'lights.h' 'light=floor(light*16.0+0.5)/16.0;' 'if(smoothMode==0) light=floor(light*16.0+0.5)/16.0;'

$m = 'multiplayer.h'
Rep $m '#include "purr_bridge.h"' "#include `"purr_bridge.h`"`n#include `"ragdoll.h`""
Rep $m '#define MP_PROTOCOL         2' '#define MP_PROTOCOL         3'
Rep $m 'float lastSeen;     //' "uint8_t down, carry;`n    float lastSeen;     //"
Rep $m 'MpPutF32(b, at, p->reload);' 'MpPutF32(b, at, p->reload); MpPutU8(b, at, p->down); MpPutU8(b, at, p->carry);'
Rep $m 'p->reload = Clamp(MpFinite(reload, 0.0f), 0.0f, 60.0f);' @'
p->reload = Clamp(MpFinite(reload, 0.0f), 0.0f, 60.0f);
    if (!MpGetU8(b, size, at, &p->down) || !MpGetU8(b, size, at, &p->carry)) return false;
    if (p->carry >= MP_MAX_PLAYERS) p->carry = 0;
'@
Rep $m 'p->reload = tmp.reload;' 'p->reload = tmp.reload; p->down = tmp.down; p->carry = tmp.carry;'
Rep $m 'p->ammo = 0;' 'p->ammo = 0; p->down = p->carry = 0;'
Rep $m 'uint8_t hbuf[16];' 'uint8_t hbuf[32];'
Rep $m 'uint8_t out[16];' 'uint8_t out[32];'
Cut $m 'static void MpPutHit(' 'static void MpLocalShotFired(' @'
static void MpPutHit(uint8_t *buf, int *at, uint8_t target, uint8_t byId, float dmg, Vector3 v = Vector3{})
{
    MpPutU8(buf, at, target);
    MpPutU8(buf, at, byId);
    MpPutF32(buf, at, dmg);
    MpPutF32(buf, at, v.x); MpPutF32(buf, at, v.y); MpPutF32(buf, at, v.z);
}
'@
Rep $m 'MpPutHit(hbuf, &at, (uint8_t)id, 1, dmgByTarget[id]);' 'MpPutHit(hbuf, &at, (uint8_t)id, 1, dmgByTarget[id], Vector3Scale(shot->look, 5.0f));'
Rep $m 'MpPutHit(hbuf, &hat, (uint8_t)id, m->myId, dmgByTarget[id]);' 'MpPutHit(hbuf, &hat, (uint8_t)id, m->myId, dmgByTarget[id], Vector3Scale(shot->look, 5.0f));'
Cut $m 'static void MpApplyLocalDamage(' 'static void MpHandleDeathAtHost(' @'
static void MpApplyLocalDamage(Multiplayer *m, Player *player, Stats *stats, float dmg, uint8_t byId, Vector3 v)
{
    if (!stats || !player || !isfinite(dmg) || dmg < 0.0f) return;
    if (!(Vector3Length(v) <= 30.0f)) v = Vector3{};
    stats->hp = fmaxf(0.0f, stats->hp - fminf(dmg, 500.0f));
    if (dmg > 0) m->hurtFlash = 0.45f;
    else me.noCarry = 0.5f;         // thrown
    if (!me.down && stats->hp <= 0.0f)
    {
        GoDown(player, false);
        snprintf(m->killMsg, sizeof m->killMsg, "@@KILL@@", (unsigned)byId);
        m->killMsgTime = 3.0f;
        MpSendDeath(m, m->myId, byId);
    }
    if (me.down) Knock(v);
}

static bool MpGetHit(const uint8_t *b, int size, uint8_t *target, uint8_t *byId, float *dmg, Vector3 *v)
{
    int at = 6;
    return MpGetU8(b, size, &at, target) && MpGetU8(b, size, &at, byId) && MpGetF32(b, size, &at, dmg) &&
           MpGetF32(b, size, &at, &v->x) && MpGetF32(b, size, &at, &v->y) && MpGetF32(b, size, &at, &v->z);
}

static void MpHandleHitAtHost(Multiplayer *m, uint32_t peer, const uint8_t *buf, int size,
                              Player *player, Stats *stats, float now)
{
    (void)now;
    uint8_t target = 0, byId = 0; float dmg = 0; Vector3 v = {};
    uint8_t sender = MpIdForPeer(m, peer);
    if (!sender || !MpGetHit(buf, size, &target, &byId, &dmg, &v)) return;
    if (target == 1) { MpApplyLocalDamage(m, player, stats, dmg, sender, v); return; }
    if (target < 2 || target >= MP_MAX_PLAYERS) return;
    if (!m->players[target].active || !m->peerOf[target]) return;
    uint8_t out[32];
    int oat = MpHeader(out, MP_PKT_HIT);
    MpPutHit(out, &oat, target, sender, dmg, v);
    purr_mp_send(m->peerOf[target], out, (uint32_t)oat);
}

static void MpHandleHitAtClient(Multiplayer *m, uint32_t peer, const uint8_t *buf, int size,
                                Player *player, Stats *stats, float now)
{
    (void)now;
    if (!m->connected || peer != m->hostPeer) return;
    uint8_t target = 0, byId = 0; float dmg = 0; Vector3 v = {};
    if (!MpGetHit(buf, size, &target, &byId, &dmg, &v) || target != m->myId) return;
    MpApplyLocalDamage(m, player, stats, dmg, byId, v);
}

static void MpThrowBody(Multiplayer *m, int target, Vector3 v)
{
    uint8_t out[32];
    int at = MpHeader(out, MP_PKT_HIT);
    MpPutHit(out, &at, (uint8_t)target, m->myId, 0.0f, v);
    if (m->mode == MP_HOST) { if (m->peerOf[target]) purr_mp_send(m->peerOf[target], out, (uint32_t)at); }
    else if (m->connected) purr_mp_send(0, out, (uint32_t)at);
}
'@
Rep $m 'out[n].radius = MP_PLAYER_RADIUS;' 'out[n].radius = m->players[id].down ? 0.7f : MP_PLAYER_RADIUS;'
Rep $m 'out[n].height = BODY_HEIGHT;' 'out[n].height = m->players[id].down ? 0.6f : BODY_HEIGHT;'
Rep $m 'out->maxHp = stats ? stats->maxHp : 100.0f;' "out->maxHp = stats ? stats->maxHp : 100.0f;`n    out->down = me.down; out->carry = me.carrying;"
Rep $m 'DrawBillboard(view, playerTex, center,' "if (p->down) continue;`n        DrawBillboard(view, playerTex, center,"
Rep $m 'p->render.y + BODY_HEIGHT + 0.38f' 'p->render.y + (p->down ? 0.8f : BODY_HEIGHT) + 0.38f'
Rep $m 'if (m->pickupTimer > 0.0f || !inv) return;' 'if (m->pickupTimer > 0.0f || !inv || me.down) return;'
Rep $m 'm->hurtFlash = 0.0f;' 'm->hurtFlash = 0.0f; me.carrying = me.carriedBy = 0;'
Rep $m 'hint = "F2' 'hint = "F12 !connect'
Rep $m ([regex]::Unescape('F2 \u2014 \u0437')) ([regex]::Unescape('\u0437'))
$files[$m] = $files[$m].Replace('@@KILL@@', [regex]::Unescape('\u0412\u0430\u0441 \u0441\u0432\u0430\u043b\u0438\u043b \u0438\u0433\u0440\u043e\u043a %u'))

if ($bad.Count) { Write-Host "NOT FOUND, nothing changed:"; $bad; exit 1 }
$utf8 = New-Object Text.UTF8Encoding($true)
foreach ($f in @($files.Keys)) {
    Copy-Item $f "$f.bak" -Force
    [IO.File]::WriteAllText("$PSScriptRoot\$f", $files[$f].Replace("`n", "`r`n"), $utf8)
}
Write-Host "DONE. Old versions saved as *.bak"