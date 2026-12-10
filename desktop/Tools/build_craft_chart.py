"""Build the unlit material for the two authored marine displays."""
import unreal

ROOT = "/Game/Coastal/Materials"
NAME = "M_CraftChart"
EDIT = unreal.MaterialEditingLibrary
ASSETS = unreal.EditorAssetLibrary


def create_chart_surface():
    path = f"{ROOT}/{NAME}"
    if ASSETS.does_asset_exist(path):
        material = ASSETS.load_asset(path)
        unreal.CoralMaterialAuthoring.reset_graph(material)
    else:
        tools = unreal.AssetToolsHelpers.get_asset_tools()
        material = tools.create_asset(NAME, ROOT, unreal.Material, unreal.MaterialFactoryNew())
    material.set_editor_property("shading_model", unreal.MaterialShadingModel.MSM_UNLIT)

    def node(kind, x, y, **parameters):
        value = EDIT.create_material_expression(material, kind, x, y)
        for key, setting in parameters.items():
            value.set_editor_property(key, setting)
        return value

    world = node(unreal.MaterialExpressionWorldPosition, -710, 0)
    local = node(unreal.MaterialExpressionTransformPosition, -510, 0,
                 transform_source_type=unreal.MaterialPositionTransformSource.TRANSFORMPOSSOURCE_WORLD,
                 transform_type=unreal.MaterialPositionTransformSource.TRANSFORMPOSSOURCE_LOCAL)
    if not EDIT.connect_material_expressions(world, "", local, ""):
        raise RuntimeError("Could not connect absolute position to the display transform")

    horizontal = node(unreal.MaterialExpressionVectorParameter, -510, 170,
                      parameter_name="Horizontal", default_value=unreal.LinearColor(0, 1, 0, 0))
    vertical = node(unreal.MaterialExpressionVectorParameter, -510, 310,
                    parameter_name="Vertical", default_value=unreal.LinearColor(-1, 0, 0, 1))

    axes = node(unreal.MaterialExpressionCustom, -250, 110,
                code="return saturate(float2(dot(float4(Local,1),U),dot(float4(Local,1),V)));",
                output_type=unreal.CustomMaterialOutputType.CMOT_FLOAT2)
    inputs = []
    for name in ("Local", "U", "V"):
        pin = unreal.CustomInput()
        pin.set_editor_property("input_name", name)
        inputs.append(pin)
    axes.set_editor_property("inputs", inputs)
    for source, output, pin in ((local, "", "Local"), (horizontal, "RGBA", "U"), (vertical, "RGBA", "V")):
        if not EDIT.connect_material_expressions(source, output, axes, pin):
            raise RuntimeError(f"Could not connect chart coordinate {pin}")

    chart = node(unreal.MaterialExpressionTextureSampleParameter2D, 30, 90,
                 parameter_name="NavigationChart", texture=unreal.load_asset("/Engine/EngineResources/WhiteSquareTexture"))
    if not EDIT.connect_material_expressions(axes, "", chart, ""):
        raise RuntimeError("Could not connect the local screen coordinates")
    level = node(unreal.MaterialExpressionScalarParameter, 30, 250, parameter_name="DisplayLuminance", default_value=1.1)
    emission = node(unreal.MaterialExpressionMultiply, 270, 90)
    exposure = node(unreal.MaterialExpressionEyeAdaptationInverse, 470, 90)
    if not (EDIT.connect_material_expressions(chart, "RGB", emission, "A") and
            EDIT.connect_material_expressions(level, "", emission, "B") and
            EDIT.connect_material_expressions(emission, "", exposure, "") and
            EDIT.connect_material_property(exposure, "EyeAdaptationInverse", unreal.MaterialProperty.MP_EMISSIVE_COLOR)):
        raise RuntimeError("Could not connect chart pixels to emission")
    EDIT.recompile_material(material)
    if not ASSETS.save_loaded_asset(material, only_if_is_dirty=False):
        raise RuntimeError(f"Could not save {path}")
    unreal.log(f"Saved marine chart material {path}")


if __name__ == "__main__":
    create_chart_surface()
