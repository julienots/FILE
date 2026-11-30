extends Node
## Mesure de la charge de rendu (draw calls, primitives, objets) à quelques endroits.
func run(main: Node) -> void:
	var p: Player = main.player
	for spot in [[Vector3(13.6, 3.2, 6.6), -PI * 0.5, "chambre"], [Vector3(9.0, 0.06, 4.0), PI, "salon"], [Vector3(11.0, 0.06, 18.5), 0.0, "rue"]]:
		p.place(spot[0], spot[1])
		for i in 6: await get_tree().process_frame
		var t0 := Time.get_ticks_usec()
		for i in 3: await get_tree().process_frame
		print("PERF %-8s draws=%d prims=%d objs=%d mem_vid=%dMB nodes=%d process_ms=%.1f" % [spot[2],
			Performance.get_monitor(Performance.RENDER_TOTAL_DRAW_CALLS_IN_FRAME),
			Performance.get_monitor(Performance.RENDER_TOTAL_PRIMITIVES_IN_FRAME),
			Performance.get_monitor(Performance.RENDER_TOTAL_OBJECTS_IN_FRAME),
			Performance.get_monitor(Performance.RENDER_VIDEO_MEM_USED) / 1048576,
			Performance.get_monitor(Performance.OBJECT_NODE_COUNT),
			Performance.get_monitor(Performance.TIME_PROCESS) * 1000.0])
	print("MEM textures=%dMB buffers=%dMB video=%dMB" % [Performance.get_monitor(Performance.RENDER_TEXTURE_MEM_USED) / 1048576, Performance.get_monitor(Performance.RENDER_BUFFER_MEM_USED) / 1048576, Performance.get_monitor(Performance.RENDER_VIDEO_MEM_USED) / 1048576])
	var list := RenderingServer.texture_debug_usage()
	list.sort_custom(func(a, b): return int(a.bytes) > int(b.bytes))
	var tot := 0
	for d in list: tot += int(d.bytes)
	print("TEXCOUNT ", list.size(), " total ", tot / 1048576, "MB")
	for i in 25:
		var d: Dictionary = list[i]
		print("TEX %6.1fMB %dx%d fmt=%d %s" % [float(d.bytes) / 1048576.0, d.width, d.height, d.format, String(d.path).get_file()])
	get_tree().quit()
