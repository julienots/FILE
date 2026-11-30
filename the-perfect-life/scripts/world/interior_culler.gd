class_name InteriorCuller
extends Node
## Masque les meubles qu'on ne peut pas voir : l'étage quand on est au rez-de-chaussée (et
## inversement), tout l'intérieur quand on est loin dehors. Divise le rendu de la maison par 2 à 3.

const F2 := HouseBuilder.FLOOR2

var player: Node3D
var rdc: Array[Node3D] = []
var etage: Array[Node3D] = []
var _state := ""

func setup(house: Node3D, p: Node3D) -> void:
	player = p
	var inv := house.global_transform.affine_inverse()
	for n in get_tree().get_nodes_in_group("prop"):
		var prop := n as Node3D
		if not house.is_ancestor_of(prop):
			continue
		var lp := inv * prop.global_position
		if lp.x < -0.2 or lp.x > 16.2 or lp.z < -0.2 or lp.z > 12.2:
			continue    # extérieur (terrasse, jardin) : toujours visible
		if lp.y > F2 - 0.2:
			etage.append(prop)
		else:
			rdc.append(prop)

func _process(_d: float) -> void:
	if player == null:
		return
	var p := player.global_position
	var inside := p.x > -0.5 and p.x < 16.5 and p.z > -0.5 and p.z < 12.5
	var near := p.x > -6.0 and p.x < 22.0 and p.z > -8.0 and p.z < 22.0
	var upstairs := p.y > F2 - 0.6
	var state := "loin"
	if inside:
		state = "etage" if upstairs else "rdc"
	elif near:
		state = "proche"
	if state == _state:
		return
	_state = state
	var show_rdc := state == "rdc" or state == "proche"
	var show_etage := state == "etage" or state == "proche"
	for n in rdc:
		n.visible = show_rdc
	for n in etage:
		n.visible = show_etage
