"""Run with UnrealEditor-Cmd -run=pythonscript. Rebuilds only the two RP_ assets."""
import unreal

for character in ("Sphene", "Yshtola"):
    mesh = unreal.load_asset(f"/Game/SenkaBanren/Demo/Rig/{character}/SK_{character}")
    assert mesh, character
    profile = unreal.FullBodyRigAuthoring.bake_profile(mesh, character)
    assert profile and unreal.EditorAssetLibrary.save_loaded_asset(profile, False), character
    unreal.log("PoseLab baked " + profile.get_path_name())
