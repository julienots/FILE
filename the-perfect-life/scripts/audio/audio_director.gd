class_name AudioDirector
extends Node
## Bande-son procédurale, PRÉCALCULÉE une seule fois au lancement (aucun calcul par échantillon
## pendant le jeu : indispensable sur téléphone). Trois boucles mixées selon la suspicion :
## nappe douce → drone grave qui bat → acouphène ; plus un « stinger » et un bourdonnement.

const RATE := 16000

var pad: AudioStreamPlayer
var drone: AudioStreamPlayer
var tinnitus: AudioStreamPlayer
var sting: AudioStreamPlayer
var buzz: AudioStreamPlayer
var _hum := 0.0

func _ready() -> void:
	add_to_group("audio_director")
	pad = _player(_make_pad(), true)
	drone = _player(_make_drone(), true)
	tinnitus = _player(_make_tone(4186.0, 2.0, 0.25), true)
	buzz = _player(_make_buzz(), true)
	sting = _player(_make_sting(), false)
	for p in [pad, drone, tinnitus, buzz]:
		p.play()
	buzz.volume_db = -80.0

func _player(stream: AudioStreamWAV, loop: bool) -> AudioStreamPlayer:
	if loop:
		stream.loop_mode = AudioStreamWAV.LOOP_FORWARD
		stream.loop_end = stream.data.size() / 2
	var p := AudioStreamPlayer.new()
	p.stream = stream
	add_child(p)
	return p

func _wav(samples: PackedFloat32Array) -> AudioStreamWAV:
	var data := PackedByteArray()
	data.resize(samples.size() * 2)
	for i in samples.size():
		data.encode_s16(i * 2, int(clampf(samples[i], -1.0, 1.0) * 32000.0))
	var w := AudioStreamWAV.new()
	w.format = AudioStreamWAV.FORMAT_16_BITS
	w.mix_rate = RATE
	w.stereo = false
	w.data = data
	return w

## Nappe : do majeur 7, tremolo lent, boucle parfaite de 8 s.
func _make_pad() -> AudioStreamWAV:
	var n := RATE * 8
	var out := PackedFloat32Array()
	out.resize(n)
	var f := [130.81, 164.81, 196.0, 246.94]
	for i in n:
		var t := float(i) / RATE
		var v := 0.0
		for k in 4:
			v += sin(TAU * round(f[k] * 8.0) / 8.0 * t)
		out[i] = v * 0.18 * (0.6 + 0.4 * sin(TAU * t / 8.0))
	return _wav(out)

## Drone : 55 Hz + 57,25 Hz (battement lent), boucle de 4 s.
func _make_drone() -> AudioStreamWAV:
	var n := RATE * 4
	var out := PackedFloat32Array()
	out.resize(n)
	for i in n:
		var t := float(i) / RATE
		out[i] = (sin(TAU * 55.0 * t) + 0.6 * sin(TAU * 57.25 * t) + 0.25 * sin(TAU * 110.0 * t)) * 0.3
	return _wav(out)

func _make_tone(freq: float, secs: float, amp: float) -> AudioStreamWAV:
	var n := int(RATE * secs)
	var out := PackedFloat32Array()
	out.resize(n)
	for i in n:
		out[i] = sin(TAU * freq * float(i) / RATE) * amp
	return _wav(out)

func _make_buzz() -> AudioStreamWAV:
	var n := RATE
	var out := PackedFloat32Array()
	out.resize(n)
	for i in n:
		var t := float(i) / RATE
		out[i] = (sin(TAU * 50.0 * t) + 0.5 * sin(TAU * 150.0 * t) + 0.3 * signf(sin(TAU * 100.0 * t))) * 0.25
	return _wav(out)

## Stinger : bruit filtré + cluster dissonant qui retombe (1,6 s).
func _make_sting() -> AudioStreamWAV:
	var n := int(RATE * 1.6)
	var out := PackedFloat32Array()
	out.resize(n)
	var lp := 0.0
	for i in n:
		var t := float(i) / RATE
		lp += (randf() * 2.0 - 1.0 - lp) * 0.08
		var env := exp(-t * 2.4)
		out[i] = (lp * 1.6 + sin(TAU * 311.0 * t) * 0.4 + sin(TAU * 329.6 * t) * 0.4 + sin(TAU * 69.0 * t) * 0.5) * env * 0.6
	return _wav(out)

func stinger(strength: float) -> void:
	sting.volume_db = linear_to_db(clampf(strength, 0.05, 1.0) * float(Game.settings.get("sfx", 0.9)) * float(Game.settings.get("master", 0.8)))
	sting.play()

func hum(seconds: float) -> void:
	_hum = maxf(_hum, seconds)

func _process(delta: float) -> void:
	_hum = maxf(0.0, _hum - delta)
	var s := Game.suspicion
	var night := 1.0 - GameClock.daylight()
	var music := float(Game.settings.get("music", 0.7)) * float(Game.settings.get("master", 0.8))
	pad.volume_db = linear_to_db(maxf(0.0001, (1.0 - s) * (1.0 - night * 0.5) * music * 0.5))
	drone.volume_db = linear_to_db(maxf(0.0001, smoothstep(0.15, 0.9, s) * music * 0.7))
	tinnitus.volume_db = linear_to_db(maxf(0.0001, smoothstep(0.6, 1.0, s) * 0.15 * music))
	buzz.volume_db = linear_to_db(0.5 * music) if _hum > 0.0 else -80.0
