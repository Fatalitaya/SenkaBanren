"""Set or verify the lab's initial editor camera. Requires -ExecutePythonScript on Lvl_PoseLab."""
import unreal as ue

level = "/Game/SenkaBanren/Demo/Lvl_PoseLab"
editor = ue.get_editor_subsystem(ue.UnrealEditorSubsystem)
world = editor.get_editor_world()
assert world.get_path_name().split(".")[0] == level, "Only Lvl_PoseLab may be saved by this script."
actors = ue.get_editor_subsystem(ue.EditorActorSubsystem)
cameras = [a for a in actors.get_all_level_actors()
           if isinstance(a, ue.CameraActor) and a.get_actor_label().startswith("Pose_")]
assert len(cameras) == 5
if "-PoseLabSetView" in ue.SystemLibrary.get_command_line().split():
    # UE 5.9 requires a non-null proxy mesh in the editor. A camera's scale
    # only affects its model, so shrink that without moving the reference views.
    for camera in cameras:
        camera.set_actor_scale3d(ue.Vector(.01, .01, .01))
    actors.set_selected_level_actors([])
    editor.set_level_viewport_camera_info(ue.Vector(0, 252, 104), ue.Rotator(yaw=-90, pitch=-5))
    world.modify()
    assert ue.get_editor_subsystem(ue.LevelEditorSubsystem).save_current_level()
position, rotation = editor.get_level_viewport_camera_info()
ue.log(f"PoseLab viewport {position} {rotation}")
assert abs(position.y-252) < .1 and abs(rotation.yaw + 90.) < .1
assert all(abs(c.get_actor_scale3d().x-.01) < .001 for c in cameras)
