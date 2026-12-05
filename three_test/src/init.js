// init.js
// one-time startup: build the three.js objects described by g.params and store them in g.gpu.
import {
  WebGLRenderer, Scene, PerspectiveCamera, Mesh, BoxGeometry, MeshStandardMaterial,
  DirectionalLight, AmbientLight, Color,
} from "three";

export function init(g, canvas) {
  const p = g.params, gpu = g.gpu;

  gpu.renderer = new WebGLRenderer({ canvas, antialias: true });
  gpu.scene = new Scene();
  gpu.scene.background = new Color(0xcfdbe3);

  gpu.camera = new PerspectiveCamera(p.fov_deg, 1, p.near, p.far);
  gpu.camera.position.set(0, 0.8, 4);
  gpu.camera.lookAt(0, 0, 0);

  gpu.cube = new Mesh(new BoxGeometry(1.4, 1.4, 1.4), new MeshStandardMaterial({ color: 0xb03a2e, roughness: 0.6 }));
  gpu.scene.add(gpu.cube);

  const sun = new DirectionalLight(0xfff1d6, 3);
  sun.position.set(3, 4, 2);
  gpu.scene.add(sun);
  gpu.scene.add(new AmbientLight(0xbfd2e0, 0.6));
}
