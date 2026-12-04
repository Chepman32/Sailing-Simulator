// Bake the supplied modular tower into two exterior material sections for Meridian.
import { createHash } from 'node:crypto';
import { readFileSync, writeFileSync } from 'node:fs';
import { dirname, join } from 'node:path';
import { BufferAttribute, BufferGeometry, Matrix4 } from 'three';
import { mergeGeometries } from 'three/examples/jsm/utils/BufferGeometryUtils.js';
import { MeshoptSimplifier } from 'meshoptimizer';

const [, , input, output] = process.argv;
if (!input || !output) throw new Error('Expected scene.gltf and the destination GLB');
const source = JSON.parse(readFileSync(input, 'utf8'));
const binary = readFileSync(join(dirname(input), source.buffers[0].uri));
const modules = new Map();
const sections = new Map();
await MeshoptSimplifier.ready;

function attribute(index, components) {
    const accessor = source.accessors[index];
    const view = source.bufferViews[accessor.bufferView];
    const Type = { 5125: Uint32Array, 5126: Float32Array }[accessor.componentType];
    if (!Type || (view.byteStride && view.byteStride !== components * Type.BYTES_PER_ELEMENT)) {
        throw new Error('Unexpected tower vertex format');
    }
    const offset = binary.byteOffset + (view.byteOffset ?? 0) + (accessor.byteOffset ?? 0);
    return new Type(binary.buffer, offset, accessor.count * components);
}

function moduleGeometry(part) {
    const position = attribute(part.attributes.POSITION, 3);
    const normal = attribute(part.attributes.NORMAL, 3);
    const uv = attribute(part.attributes.TEXCOORD_0, 2);
    const indices = attribute(part.indices, 1);
    const key = createHash('sha256').update(position).update(normal).update(uv).update(indices).digest('hex');
    if (modules.has(key)) return modules.get(key);

    // Bound error per panel, in its own frame. Reducing an entire tower at once
    // can lose a whole row of windows or a cornice at the same relative error.
    const target = Math.max(6, 3 * Math.round(indices.length * .09 / 3));
    const [reduced] = MeshoptSimplifier.simplifyWithAttributes(indices, position, 3, uv, 2,
        [.035, .035], null, Math.min(target, indices.length), .019, ['Permissive', 'Prune']);
    const [remap, count] = MeshoptSimplifier.compactMesh(reduced);
    const geometry = new BufferGeometry().setIndex(new BufferAttribute(reduced, 1));
    for (const [name, data, size] of [['position', position, 3], ['normal', normal, 3], ['uv', uv, 2]]) {
        const packed = new Float32Array(count * size);
        for (let old = 0; old < remap.length; old++) {
            if (remap[old] !== 0xffffffff) packed.set(data.subarray(old * size, (old + 1) * size), remap[old] * size);
        }
        geometry.setAttribute(name, new BufferAttribute(packed, size));
    }
    modules.set(key, geometry);
    return geometry;
}

function visit(index, parent) {
    const node = source.nodes[index];
    if (node.name?.startsWith('UCX_')) return; // Author's physics proxies overlap the visible walls.
    const world = node.matrix ? parent.clone().multiply(new Matrix4().fromArray(node.matrix)) : parent;
    if (node.mesh !== undefined) {
        for (const part of source.meshes[node.mesh].primitives) {
            const geometry = moduleGeometry(part).clone().applyMatrix4(world);
            if (world.determinant() < 0) {
                const indices = geometry.index.array;
                for (let i = 0; i < indices.length; i += 3) [indices[i], indices[i + 1]] = [indices[i + 1], indices[i]];
            }
            if (!sections.has(part.material)) sections.set(part.material, []);
            sections.get(part.material).push(geometry);
        }
    }
    for (const child of node.children ?? []) visit(child, world);
}
for (const root of source.scenes[source.scene ?? 0].nodes) visit(root, new Matrix4());

const asset = { asset: source.asset, scene: 0, scenes: [{ nodes: [0] }], nodes: [{ mesh: 0, name: 'TowerExterior' }],
    meshes: [{ primitives: [] }], materials: [], accessors: [], bufferViews: [],
    textures: source.textures, samplers: source.samplers, extensionsUsed: source.extensionsUsed };
const chunks = [];
let size = 0;
function view(bytes) {
    const index = asset.bufferViews.push({ buffer: 0, byteOffset: size, byteLength: bytes.byteLength }) - 1;
    const pad = (4 - bytes.byteLength % 4) % 4;
    chunks.push(bytes, Buffer.alloc(pad));
    size += bytes.byteLength + pad;
    return index;
}
function accessor(attr, type, bounds = {}) {
    const bytes = Buffer.from(attr.array.buffer, attr.array.byteOffset, attr.array.byteLength);
    return asset.accessors.push({ bufferView: view(bytes), componentType: type === 'SCALAR' ? 5125 : 5126,
        type, count: attr.count, ...bounds }) - 1;
}
for (const [index, parts] of sections) {
    const shell = mergeGeometries(parts);
    shell.computeBoundingBox();
    const bounds = { min: shell.boundingBox.min.toArray(), max: shell.boundingBox.max.toArray() };
    const part = { attributes: { POSITION: accessor(shell.attributes.position, 'VEC3', bounds),
        NORMAL: accessor(shell.attributes.normal, 'VEC3'), TEXCOORD_0: accessor(shell.attributes.uv, 'VEC2') },
        indices: accessor(new BufferAttribute(new Uint32Array(shell.index.array), 1), 'SCALAR'),
        material: asset.materials.push(source.materials[index]) - 1 };
    asset.meshes[0].primitives.push(part);
    console.log(source.materials[index].name, shell.index.count / 3, 'exterior triangles');
}
asset.images = source.images.map(image => ({
    bufferView: view(readFileSync(join(dirname(input), image.uri))), mimeType: 'image/jpeg',
}));
asset.buffers = [{ byteLength: size }];
const json = Buffer.from(JSON.stringify(asset));
const padded = Math.ceil(json.length / 4) * 4;
const header = Buffer.alloc(20);
header.write('glTF'); header.writeUInt32LE(2, 4); header.writeUInt32LE(28 + padded + size, 8);
header.writeUInt32LE(padded, 12); header.write('JSON', 16);
const bin = Buffer.alloc(8);
bin.writeUInt32LE(size, 0); bin.write('BIN', 4);
writeFileSync(output, Buffer.concat([header, json, Buffer.alloc(padded - json.length, 32), bin, ...chunks]));
