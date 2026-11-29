extends SceneTree

# mem-probe.gd -- load N copies of one script, reload one of them R times,
# and print the process RSS at each step. See mem-probe.sh.
#
# RSS is read by spawning `cat`: Godot's FileAccess reports /proc files as
# empty (they have no size), so reading /proc/self/statm directly returns "".

const N_SCRIPTS = 20
const N_RELOADS = 10

func rss_kb() -> int:
	var out := []
	OS.execute("cat", ["/proc/%d/statm" % OS.get_process_id()], out)
	var parts := String(out[0]).split(" ")
	return int(parts[1]) * 4

func _init() -> void:
	print("[mem] start RSS=%d kB" % rss_kb())
	var scripts := []
	for i in N_SCRIPTS:
		scripts.append(load("res://scripts/s%02d.tur" % i))
		print("[mem] after load %d RSS=%d kB" % [i + 1, rss_kb()])
	for r in N_RELOADS:
		scripts[0].reload()
		print("[mem] after reload %d RSS=%d kB" % [r + 1, rss_kb()])
	scripts.clear()
	print("[mem] after dropping all RSS=%d kB" % rss_kb())
	# A script loaded after all that churn still dispatches.
	var n := Node2D.new()
	root.add_child(n)
	n.set_script(load("res://scripts/s05.tur"))
	n.call("_process", 0.016)
	print("[mem] dispatch after churn ok, pos=%s RSS=%d kB" % [str(n.position), rss_kb()])
	quit(0)
