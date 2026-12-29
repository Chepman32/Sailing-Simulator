import assert from "node:assert/strict";
import test from "node:test";
import { Vector3 } from "three";
import { HumanFigure } from "../../src/simulator/vessel/HumanFigure";

test("the skipper releases each hand independently with rigid finger segments", () => {
  const figure = new HumanFigure(undefined, true);
  try {
    const mesh = figure.mesh;
    const { bones } = mesh.skeleton;
    const fingers = bones.filter((bone) => bone.name.startsWith("Digit_"));
    assert.equal(fingers.length, 2 * (3 * 4 + 2));
    const lengths = fingers.map((bone) => bone.position.length());
    const nails = mesh.geometry.getAttribute("region");
    const nail = nails.array.indexOf(11);
    assert.ok(nail >= 0);
    const rest = mesh.getVertexPosition(nail, new Vector3());
    for (let step = 0; step <= 20; step++) {
      figure.openHand("L", step / 20);
      mesh.updateMatrixWorld(true);
      for (const [index, bone] of fingers.entries()) {
        const joint = bone.getWorldPosition(new Vector3());
        const parent = bone.parent!.getWorldPosition(new Vector3());
        assert.ok(Math.abs(joint.distanceTo(parent) - lengths[index]!) < 1e-6);
        if (bone.name.startsWith("Digit_R")) assert.equal(bone.quaternion.w, 1);
      }
    }
    assert.ok(mesh.getVertexPosition(nail, new Vector3()).y < rest.y - 0.02);
    figure.resetPose();
    mesh.updateMatrixWorld(true);
    assert.ok(mesh.getVertexPosition(nail, new Vector3()).distanceTo(rest) < 1e-6);
  } finally {
    figure.dispose();
  }
});
