// draw.js
// sim -> pixels. Reads g.sim and g.input, writes only g.gpu objects.

export function draw(g, alpha) {
  const { renderer, scene, camera, cube } = g.gpu;
  const i = g.input, c = g.sim.cube;

  // resize only when the window actually changed
  const w = Math.floor(i.width * i.pixel_ratio), h = Math.floor(i.height * i.pixel_ratio);
  if (renderer.domElement.width !== w || renderer.domElement.height !== h) {
    renderer.setPixelRatio(i.pixel_ratio);
    renderer.setSize(i.width, i.height, false);
    camera.aspect = i.width / i.height;
    camera.updateProjectionMatrix();
  }

  cube.rotation.x = c.prev.x + (c.rot.x - c.prev.x) * alpha;
  cube.rotation.y = c.prev.y + (c.rot.y - c.prev.y) * alpha;
  renderer.render(scene, camera);
}
