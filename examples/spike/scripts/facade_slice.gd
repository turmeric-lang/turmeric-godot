@tool
extends SceneTree

# The generated facade is evaluated per script as a SLICE: the handle types,
# plus the wrappers the script names (src/bridge/facade_slice.h). Evaluating
# all 2542 wrappers cost ~31 MB per script and again per reload.
#
# Four things can go wrong with that, and each is asserted here:
#
#   1. a wrapper the script names is missing from its slice
#   2. a reload keeps the old slice instead of taking the new source's
#   3. the whole-facade fallback (a script that reaches other files) breaks
#   4. the cost comes back

var failures := 0

func check(ok: bool, what: String) -> void:
	if ok:
		print("[facade_slice] ok: ", what)
	else:
		failures += 1
		printerr("[facade_slice] FAIL: ", what)

func rss_kb() -> int:
	# FileAccess reads /proc files as empty (they report no size).
	var out := []
	OS.execute("cat", ["/proc/%d/statm" % OS.get_process_id()], out)
	if out.is_empty():
		return -1
	var parts := String(out[0]).split(" ")
	return int(parts[1]) * 4 if parts.size() > 1 else -1

func make_script(path: String, src: String) -> Object:
	var s = ClassDB.instantiate("TurmericScript")
	s.set_path(path)
	s.source_code = src
	s.reload()
	return s

func _init() -> void:
	# --- 1. wrappers from two classes, named once each ---------------------
	var src_a := """
(defn set-it [v : float]
  (node2d/set-skew (:: (node/self) :Node2DHandle) v))
(defn get-it [] : float
  (node2d/get-skew (:: (node/self) :Node2DHandle)))
(defn hide-it []
  (canvasitem/set-visible
    (node2d-handle->canvasitem-handle (:: (node/self) :Node2DHandle)) false))
"""
	var script = make_script("res://scripts/facade_slice_a.tur", src_a)
	var node := Node2D.new()
	node.set_script(script)
	root.add_child(node)
	await process_frame
	node.call("set-it", 0.25)
	check(absf(node.skew - 0.25) < 0.001, "node2d/set-skew reached the node")
	check(absf(float(node.call("get-it")) - 0.25) < 0.001, "node2d/get-skew read it back")
	node.call("hide-it")
	check(not node.visible, "canvasitem/set-visible, through the generated up-coercion")

	# --- 2. a reload takes the new source's slice ---------------------------
	script.source_code = """
(defn turn-it [r : float]
  (node2d/set-rotation (:: (node/self) :Node2DHandle) r))
"""
	script.reload()
	node.call("turn-it", 0.5)
	check(absf(node.rotation - 0.5) < 0.001, "a wrapper first named after a reload works")

	# --- 3. a script that reaches other files gets the whole facade --------
	# `load` in the text is enough to say the text cannot be trusted to name
	# everything the script calls; nothing is actually loaded.
	var whole = make_script("res://scripts/facade_slice_whole.tur", """
;; (load "elsewhere.tur") would bring in callers this file does not show.
(defn scale-it [s : float]
  (node2d/set-skew (:: (node/self) :Node2DHandle) s))
""")
	var node2 := Node2D.new()
	node2.set_script(whole)
	root.add_child(node2)
	await process_frame
	node2.call("scale-it", 0.75)
	check(absf(node2.skew - 0.75) < 0.001, "the whole-facade fallback still runs")

	# --- 4. the cost --------------------------------------------------------
	# 31 MB a script before; under 2 MB now. The bound is loose on purpose:
	# it is here to catch the facade coming back whole, not to pin a number.
	if OS.get_name() == "Linux" and rss_kb() > 0:
		var keep := []
		var before := rss_kb()
		for i in 20:
			keep.append(make_script("res://scripts/facade_slice_m%02d.tur" % i, src_a))
		var per_script := float(rss_kb() - before) / 20.0 / 1024.0
		print("[facade_slice] %.2f MB per script" % per_script)
		check(per_script < 8.0, "a script costs under 8 MB (was 31)")
		before = rss_kb()
		for i in 10:
			keep[0].reload()
		var per_reload := float(rss_kb() - before) / 10.0 / 1024.0
		print("[facade_slice] %.2f MB per reload" % per_reload)
		check(per_reload < 8.0, "a reload costs under 8 MB (was 28)")
	else:
		print("[facade_slice] memory bound skipped (needs /proc)")

	node.queue_free()
	node2.queue_free()
	if failures == 0:
		print("[facade_slice] all assertions passed")
	quit(1 if failures > 0 else 0)
