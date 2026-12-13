extends RefCounted
## The fight minigame. MUST stay bit-for-bit identical to the harness's
## crates/common/src/sim.rs (and web/sim.js, ported here line for line): the
## server replays the button toggles and only credits a catch if it lands there
## too. Only + - * / comparisons and floor on doubles; the LCG in 64-bit ints.
var s: int
var h: float
var fill: float
var drain: float
var sc: float
var rs: float
var style: int
var max_ticks: int
var bar: float
var bv := 0.0
var fish := 0.5
var tgt := 0.5
var spd := 0.0
var timer := 0
var prog := 0.3
var t := 0
var inside := false
var top: float

func _init(seed: int, p: Dictionary) -> void:
	s = seed
	h = p.h; fill = p.fill; drain = p.drain; sc = p.sc; rs = p.rs; style = p.style; max_ticks = p.max_ticks
	bar = 0.5 - h / 2.0
	top = 1.0 - h

func rnd() -> float:
	s = (s * 1664525 + 1013904223) % 4294967296
	return float(s) / 4294967296.0

func retarget() -> void:
	var u1 := rnd()
	var u2 := rnd()
	match style:
		0: # steady
			tgt = 0.2 + u1 * 0.6
			timer = int(floor((90.0 + u2 * 60.0) * rs))
			spd = 0.015 * sc
		1: # darter
			tgt = fish + (u1 - 0.5) * 0.5
			if tgt < 0.05: tgt = 0.05
			if tgt > 0.95: tgt = 0.95
			timer = int(floor((14.0 + u2 * 22.0) * rs))
			spd = 0.09 * sc
		2: # bulldog
			tgt = u1 * u1 * 0.7
			timer = int(floor((40.0 + u2 * 50.0) * rs))
			spd = 0.035 * sc
		3: # runner
			if fish < 0.5: tgt = 0.75 + u1 * 0.2
			else: tgt = 0.05 + u1 * 0.2
			timer = int(floor((80.0 + u2 * 90.0) * rs))
			spd = 0.012 * sc
		_: # jumper
			var u3 := rnd()
			if u1 < 0.3:
				tgt = 0.85 + u2 * 0.13
				timer = int(floor((25.0 + u3 * 20.0) * rs))
				spd = 0.12 * sc
			else:
				tgt = 0.15 + u2 * 0.35
				timer = int(floor((50.0 + u3 * 60.0) * rs))
				spd = 0.02 * sc

## Advance one 1/60 s tick. Returns "landed", "escaped" or "".
func step(pressed: bool) -> String:
	if pressed: bv = bv + 0.0011
	else: bv = bv - 0.0011
	bv = bv * 0.93
	bar = bar + bv
	if bar < 0.0:
		bar = 0.0
		bv = 0.0
	if bar > top:
		bar = top
		bv = 0.0
	timer = timer - 1
	if timer <= 0: retarget()
	fish = fish + (tgt - fish) * spd
	inside = fish >= bar and fish <= bar + h
	if inside: prog = prog + fill
	elif t >= 60: prog = prog - drain
	t = t + 1
	if prog >= 1.0: return "landed"
	if prog <= 0.0: return "escaped"
	if t >= max_ticks: return "escaped"
	return ""
