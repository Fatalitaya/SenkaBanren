"""Create the isolated pose lab in UnrealEditor-Cmd. Re-running is read-only by default."""
import unreal as ue

BASE = "/Game/SenkaBanren/Demo"
LEVEL = BASE + "/Lvl_PoseLab"
RIG = BASE + "/Rig"
SEQUENCE = RIG + "/Stage/LS_PoseLab"
assets = ue.EditorAssetLibrary
actors = ue.get_editor_subsystem(ue.EditorActorSubsystem)
objects = ue.get_engine_subsystem(ue.SubobjectDataSubsystem)
helpers = ue.SubobjectDataBlueprintFunctionLibrary
vec = ue.Vector
rot = ue.Rotator
CAMERAS = (
    ("Front", (0, 585, 96), -90, -1, 47.5),
    ("Back", (0, -585, 96), 90, -1, 47.5),
    ("Side_Sphene", (-550, 0, 94), 0, -1, 57),
    ("Side_Yshtola", (550, -8, 94), 180, -1, 57),
    ("Low", (358, 456, 16), -128, 7, 54),
)


def load(path):
    obj = ue.load_asset(path)
    assert obj, path
    return obj


def set_fields(obj, **values):
    for name, value in values.items():
        obj.set_editor_property(name, value)
    return obj


def spawn(actor_class, name, location, yaw=0, pitch=0, folder="Studio"):
    actor = actors.spawn_actor_from_class(actor_class, vec(*location), rot(yaw=yaw, pitch=pitch))
    assert actor, name
    actor.set_actor_label(name)
    actor.set_folder_path(folder)
    return actor


def block(name, center, bounds, material, movable=False):
    actor = spawn(ue.StaticMeshActor, name, center, folder="Steps" if movable else "Studio")
    component = actor.get_component_by_class(ue.StaticMeshComponent)
    component.set_static_mesh(load("/Engine/BasicShapes/Cube"))
    component.set_material(0, load(f"{RIG}/Stage/M_Stage_{material}"))
    component.set_cast_shadow(False)
    actor.set_actor_scale3d(vec(*(d / 100 for d in bounds)))
    actor.set_actor_enable_collision(False)
    if movable:
        component.set_mobility(ue.ComponentMobility.MOVABLE)
    return actor


def character(seq, name, x, color):
    step = block("Step_" + name, (x - 8.6, 4, -4), (15, 35, 8), color, movable=True)
    actor = spawn(ue.SkeletalMeshActor, name, (x, 0, 0), folder="Cast")
    actor.set_actor_enable_collision(False)
    mesh = actor.get_component_by_class(ue.SkeletalMeshComponent)
    mesh.set_skeletal_mesh_asset(load(f"{RIG}/{name}/SK_{name}"))
    parent = next(h for h in objects.k2_gather_subobject_data_for_instance(actor)
                  if helpers.get_associated_object(objects.k2_find_subobject_data_from_handle(h)) == mesh)
    handle, error = objects.add_new_subobject(ue.AddNewSubobjectParams(
        parent_handle=parent, new_class=ue.FullBodyRigComponent, conform_transform_to_parent=True))
    surface = helpers.get_associated_object(objects.k2_find_subobject_data_from_handle(handle))
    assert surface and surface.get_attach_parent() == mesh, error
    set_fields(surface, profile=load(f"{RIG}/{name}/RP_{name}"), right_foot_step=step,
               self_contact=True, max_indentation_mm=7.0)
    binding = seq.add_possessable(actor)
    assert ue.FullBodyRigAuthoring.add_example(seq, binding.get_id(), mesh), name
    ue.log("PoseLab example " + name)


def studio():
    block("Ground", (0, 0, -10.03), (2000, 2000, 20), "Floor")
    block("Backdrop", (0, -550, 300), (2000, 15, 680), "Backdrop")
    for x, color in ((-85, "Cyan"), (85, "Amber")):
        block(f"Marker_{color}", (x, 37, 0), (74, 1, 0.15), color)
    for name, yaw, pitch, power, color, shadows in (
        ("Key", -56, -42, 3.3, (1, .88, .79), True),
        ("Fill", -132, -15, 1.6, (.70, .85, 1), False),
        ("Rim", 88, -32, 2.5, (.68, .84, 1), False),
    ):
        actor = spawn(ue.DirectionalLight, name, (yaw, -120, 365), yaw, pitch)
        light = actor.get_component_by_class(ue.DirectionalLightComponent)
        light.set_mobility(ue.ComponentMobility.MOVABLE)
        light.set_intensity(power)
        light.set_light_color(ue.LinearColor(*color, 1))
        light.set_cast_shadows(shadows)
        if shadows:
            set_fields(light, light_source_angle=5, dynamic_shadow_distance_movable_light=1800, dynamic_shadow_cascades=3)
    volume = spawn(ue.PostProcessVolume, "Studio exposure", (0, 0, -90))
    settings = volume.get_editor_property("settings")
    for key, value in dict(auto_exposure_method=ue.AutoExposureMethod.AEM_MANUAL, auto_exposure_bias=0.0,
                           auto_exposure_apply_physical_camera_exposure=False, bloom_intensity=.08,
                           vignette_intensity=.16, motion_blur_amount=0.).items():
        set_fields(settings, **{"override_" + key: True, key: value})
    set_fields(volume, unbound=True, settings=settings)
    spawn(ue.PlayerStart, "PlayerStart", (-780, 260, 108))
    for label, point, yaw, pitch, fov in CAMERAS:
        spawn(ue.CameraActor, "Pose_" + label, point, yaw, pitch, "Views")


def configure_views(world):
    # The project local player frames a 2.39:1 scene. Leave headroom and space below the soles.
    set_fields(world.get_world_settings(), default_game_mode=ue.PoseLabGameMode)
    by_name = {a.get_actor_label(): a for a in actors.get_all_level_actors()}
    # Only one sun may supply forward shading. Keep the other two as fill lights.
    for name, priority in (("Key", 2), ("Fill", 0), ("Rim", 1)):
        set_fields(by_name[name].get_component_by_class(ue.DirectionalLightComponent),
                   forward_shading_priority=priority)
    for name in ("Sphene", "Yshtola"):
        for obj in (by_name[name], by_name["Step_" + name]):
            set_fields(obj, tags=["PoseLab." + name])
    by_name["Backdrop"].set_actor_location(vec(0, -900, 300), False, True)
    for name, point, bounds in (
        ("Wall_Back", (0, 900, 300), (2000, 15, 680)),
        ("Wall_L", (-900, 0, 300), (15, 1800, 680)),
        ("Wall_R", (900, 0, 300), (15, 1800, 680)),
    ):
        if name not in by_name:
            block(name, point, bounds, "Backdrop")
    for index, (label, point, yaw, pitch, fov) in enumerate(CAMERAS, 1):
        camera = by_name["Pose_" + label]
        camera.set_actor_scale3d(vec(.01, .01, .01))
        set_fields(camera, tags=[f"PoseLab.View{index}"])
        camera.set_actor_location_and_rotation(vec(*point), rot(yaw=yaw, pitch=pitch), False, True)
        if label == "Front":
            set_fields(camera, auto_activate_for_player=ue.AutoReceiveInput.PLAYER0)
        set_fields(camera.get_component_by_class(ue.CameraComponent), field_of_view=fov,
                   constrain_aspect_ratio=False)


def create():
    world = ue.EditorLoadingAndSavingUtils.new_blank_map(False)
    assert ue.EditorLoadingAndSavingUtils.save_map(world, LEVEL)
    world = ue.get_editor_subsystem(ue.UnrealEditorSubsystem).get_editor_world()
    studio()
    seq = ue.AssetToolsHelpers.get_asset_tools().create_asset(
        "LS_PoseLab", RIG + "/Stage", ue.LevelSequence, ue.LevelSequenceFactoryNew())
    assert seq
    seq.set_display_rate(ue.FrameRate(24, 1))
    seq.set_playback_start(0)
    seq.set_playback_end(96)
    seq.set_view_range(0, 4.1)
    character(seq, "Sphene", -85, "Cyan")
    character(seq, "Yshtola", 85, "Amber")
    player = spawn(ue.LevelSequenceActor, "LS_PoseLab", (0, 0, 232))
    player.set_sequence(seq)
    settings = player.get_editor_property("playback_settings")
    set_fields(settings, auto_play=True, loop_count=ue.MovieSceneSequenceLoopCount(value=-1))
    set_fields(player, playback_settings=settings)
    configure_views(world)
    actors.set_selected_level_actors([])
    assert assets.save_loaded_asset(seq, False)
    assert ue.EditorLoadingAndSavingUtils.save_map(world, LEVEL)


def verify():
    world = ue.EditorLoadingAndSavingUtils.load_map(LEVEL)
    seq = load(SEQUENCE)
    assert len(seq.get_bindings()) == 2 and seq.get_display_rate().numerator == 24
    assert len([a for a in actors.get_all_level_actors() if isinstance(a, ue.CameraActor)]) == 5
    for binding in seq.get_bindings():
        actor, = seq.locate_bound_objects(binding, world)
        surface = actor.get_component_by_class(ue.FullBodyRigComponent)
        assert surface.get_editor_property("profile")
        assert surface.get_editor_property("right_foot_step").get_actor_label() == "Step_" + actor.get_actor_label()
        track, = binding.get_tracks()
        assert isinstance(track, ue.MovieSceneControlRigParameterTrack)
        section, = track.get_sections()
        assert any(c.get_num_keys() >= 5 for c in section.get_all_channels())
        ue.log("PoseLab verified " + actor.get_actor_label())


if not assets.does_asset_exist(LEVEL) and not assets.does_asset_exist(SEQUENCE):
    create()
elif "-PoseLabRebuildExample" in ue.SystemLibrary.get_command_line().split():
    # Rebuild only the generated lab tracks. -PoseLabRefreshPresets also updates the four stock poses.
    world = ue.EditorLoadingAndSavingUtils.load_map(LEVEL)
    sequence = load(SEQUENCE)
    for binding in sequence.get_bindings():
        actor, = sequence.locate_bound_objects(binding, world)
        assert actor.get_actor_label() in ("Sphene", "Yshtola")
        mesh = actor.get_component_by_class(ue.SkeletalMeshComponent)
        old, = binding.get_tracks()
        assert isinstance(old, ue.MovieSceneControlRigParameterTrack)
        binding.remove_track(old)
        assert ue.FullBodyRigAuthoring.add_example(sequence, binding.get_id(), mesh, False)
    assert assets.save_loaded_asset(sequence, False)
if "-PoseLabUpdateStudio" in ue.SystemLibrary.get_command_line().split():
    world = ue.EditorLoadingAndSavingUtils.load_map(LEVEL)
    configure_views(world)
    actors.set_selected_level_actors([])
    assert ue.EditorLoadingAndSavingUtils.save_map(world, LEVEL)
verify()
