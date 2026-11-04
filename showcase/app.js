/**
 * SUARA / Noise Monitoring System - Interactive 3D Product Showcase
 * Fully offline Three.js WebGL Application
 */

(function() {
  'use strict';

  // --- 1. APPLICATION STATE ---
  const state = {
    currentScene: 0,
    exploded: false,
    xray: false,
    signalFlow: true,
    activeScenarioKey: 'traffic_arterial',
    stimulusGain: 1.0,
    activeWeighting: 'A', // 'A', 'Z', 'C'
    selectedComponent: null,
    time: 0
  };

  // Scene camera choreography configurations
  const SCENE_CONFIGS = [
    {
      id: 0,
      title: "Scene 01: Product Overview",
      subtitle: "SUARA Edge Noise Monitoring System",
      desc: "Complete architectural integration: physical sensor enclosure (center), legacy Python architecture (left), and the new modular, audited New_Software suite with soundscape mapping (right).",
      camPos: { x: 0, y: 180, z: 420 },
      target: { x: 0, y: 30, z: 0 }
    },
    {
      id: 1,
      title: "Scene 02: Physical Hardware Inspection",
      subtitle: "Custom Enclosure, ESP32-S3 & Raspberry Pi 4",
      desc: "Designed with 3D printed PETG/ABS custom components (Desain_02_Ver_06). Houses omnidirectional analog sound detector with LMV324 gain stage, ESP32-S3 MCU, GY-NEO6MV2 GPS, INA219 power monitor, and Raspberry Pi 4 computing node.",
      camPos: { x: 45, y: 90, z: 220 },
      target: { x: 0, y: 20, z: 0 }
    },
    {
      id: 2,
      title: "Scene 03: Signal Acquisition & USB Framing",
      subtitle: "High-Rate Audio Sampling to Frame Pipeline",
      desc: "Acoustic pressure waves hit the electret capsule. I2S/ADC captures 48,000 Hz 32-bit audio. edge.cpp packages 6,000 float samples every 125ms into a 24,032-byte binary frame over USB CDC with magic markers 0xAA55AA55 / 0x55AA55AA.",
      camPos: { x: -80, y: 110, z: 180 },
      target: { x: -40, y: 40, z: 0 }
    },
    {
      id: 3,
      title: "Scene 04: Original Software Architecture",
      subtitle: "Monolithic Superloop & Fixed Plots",
      desc: "Software/main.py ran a monolithic superloop with raw unbounded queues, direct Matplotlib PNG generation, and no GPS state lock. Inadvertently dropped frames on queue overflow and lacked independent calibration validation.",
      camPos: { x: -220, y: 130, z: 240 },
      target: { x: -160, y: 40, z: 0 }
    },
    {
      id: 4,
      title: "Scene 05: New Software Architecture",
      subtitle: "Modular, Isolated & Regression-Tested (75/75)",
      desc: "New_Software introduces clean separation of concerns: core/acoustics.py, geolocation/gps.py, hardware/frames.py, and services/publisher.py. Fixed RingBuffer head advancement, added multi-process supervision, and strict schema validation.",
      camPos: { x: 220, y: 130, z: 240 },
      target: { x: 160, y: 40, z: 0 }
    },
    {
      id: 5,
      title: "Scene 06: Original vs New Comparison",
      subtitle: "Side-by-Side Architectural Audit",
      desc: "Compare verified changes: preserved 9 hardware GPIO pins, guaranteed 39 Python constants and 25 signatures, eliminated unhandled queue overflows, and protected sensitive location data from debug logs.",
      camPos: { x: 0, y: 220, z: 380 },
      target: { x: 0, y: 40, z: 0 }
    },
    {
      id: 6,
      title: "Scene 07: Soundscape Coarse-Cell Mapping",
      subtitle: "Privacy-Preserving Spatial Acoustic Intelligence",
      desc: "Implements B400/B500 findings: coarse ~222m grid cell hashing, duration-weighted logarithmic energy averaging, offline HTML/SVG dashboard export, and local .jsonl persistence without cloud tracking.",
      camPos: { x: 150, y: 100, z: 260 },
      target: { x: 140, y: 30, z: 0 }
    },
    {
      id: 7,
      title: "Scene 08: Engineering Evidence & Verification",
      subtitle: "Empirical Validation & Test Governance",
      desc: "Evidence-backed claims: 75/75 regression tests pass, Ruff formatting/linting 100% clean, B500 acoustic calibration report reproduced, and pin compatibility baseline strictly preserved.",
      camPos: { x: 0, y: 140, z: 320 },
      target: { x: 0, y: 25, z: 0 }
    }
  ];

  // Component metadata for 3D hotspots
  const COMPONENTS_INFO = {
    mic_sensor: {
      name: "Sound Detector Sensor (LMV324)",
      layer: "Hardware Sensing",
      badge: "VERIFIED",
      desc: "Omnidirectional electret microphone with integrated pre-amplifier (LMV324 op-amp) providing Audio, Envelope, and Gate outputs. Verified in repository photo & Hardware/Dimensi Komponen.xlsx (diameter 14.1 mm, 4mm edge resistor).",
      specs: [
        "Gain: Adjustable via R17 / onboard potentiometer",
        "Interface: Analog audio line to ESP32 ADC / I2S",
        "Capsule: High-sensitivity omnidirectional condenser",
        "Verified Source: Hardware/box_components.zip & mic_atas.stl"
      ]
    },
    esp32_s3: {
      name: "ESP32-S3 Microcontroller (N8R2)",
      layer: "Embedded Firmware",
      badge: "VERIFIED",
      desc: "Xtensa dual-core 32-bit LX7 MCU running at 80 MHz (downclocked for stability/thermal). Handles DMA I2S master receiver at 48 kHz 32-bit, calibration buttons, INA219 battery Coulomb counting, and USB CDC binary serialization.",
      specs: [
        "Core: Xtensa LX7 @ 80 MHz, 8MB Flash / 2MB PSRAM",
        "I2S Pins: WS=9, SCK=39, SD=15 (Strictly preserved)",
        "USB Frame: 24,032 bytes binary frame / 125ms",
        "Firmware: edge.cpp (Hash baseline matching)"
      ]
    },
    raspberry_pi: {
      name: "Raspberry Pi 4 Computing Node",
      layer: "Core Processing",
      badge: "VERIFIED",
      desc: "Quad-core host computer running Linux / Raspberry Pi OS. Runs 4 supervised Python processes: USB frame reader, 1/3-octave analyzer, GPS reader, and MQTT/plot publisher. Dimensions 90.9 x 62.0 x 26.0 mm.",
      specs: [
        "USB Port: /dev/ttyACM0 @ 115200 (CDC Audio Frames)",
        "UART GPS: /dev/ttyAMA0 @ 9600 (pynmea2 continuous GGA)",
        "Queues: Bounded multiprocessing queues (50 raw / 20 results)",
        "Brokers: Local Mosquitto MQTT broker on port 1883"
      ]
    },
    gps_module: {
      name: "u-blox GY-NEO6MV2 GPS Module",
      layer: "Hardware Geolocation",
      badge: "VERIFIED",
      desc: "NMEA-0183 GPS receiver with external ceramic patch antenna (25.6 x 25.6 x 8.6 mm). Communicates over UART. Geolocation module in New_Software/geolocation/gps.py reads GGA sentences, retaining last-known fix without logging sensitive coordinates.",
      specs: [
        "Dimensions: 36.2 x 26.0 x 12.2 mm (from Dimensi Komponen.xlsx)",
        "Baud Rate: 9600 bps",
        "Update Interval: 300s background cycle / continuous reader",
        "Tested Fix: ~14.37m best observed accuracy (B500 report)"
      ]
    },
    ina219_sensor: {
      name: "INA219 High-Side Power & Battery Monitor",
      layer: "Telemetry & Power",
      badge: "VERIFIED",
      desc: "Bidirectional I2C current and voltage sensor. Pin SDA=4, SCL=5. Calculates battery terminal voltage, shunt drop, and integrated Coulomb counting sent in header offset 16 of every USB frame.",
      specs: [
        "I2C Pins: SDA=4, SCL=5",
        "Voltage Range: 0 - 26V DC",
        "Resolution: 12-bit ADC current measurement",
        "Telemetry: Embedded in MQTT payload 'batt' field"
      ]
    },
    enclosure_box: {
      name: "Modular 3D Printed Chassis (Desain_02_Ver_06)",
      layer: "Mechanical Enclosure",
      badge: "VERIFIED",
      desc: "Weather-resistant custom modular enclosure containing battery holder (148mm), mic upper shield, cable hooks, and push-button brackets for calibration adjustment in the field.",
      specs: [
        "CAD Reference: Desain_02_Ver_06.zip (Inventor IPT / STL)",
        "Components: Mic_atas, Battery_holder, Cable_hook, PushButton_holder",
        "Assembly: Fastened with M3 brass standoffs & weather seals"
      ]
    }
  };

  // --- 2. THREE.JS SCENE SETUP ---
  const container = document.getElementById('canvas-container');
  const scene = new THREE.Scene();
  scene.background = new THREE.Color(0x070b14);
  scene.fog = new THREE.FogExp2(0x070b14, 0.0012);

  const camera = new THREE.PerspectiveCamera(45, window.innerWidth / window.innerHeight, 1, 3000);
  camera.position.set(0, 180, 420);

  const renderer = new THREE.WebGLRenderer({ antialias: true, alpha: false, powerPreference: 'high-performance' });
  renderer.setSize(window.innerWidth, window.innerHeight);
  renderer.setPixelRatio(Math.min(window.devicePixelRatio, 2));
  renderer.shadowMap.enabled = true;
  renderer.shadowMap.type = THREE.PCFSoftShadowMap;
  renderer.toneMapping = THREE.ACESFilmicToneMapping;
  renderer.toneMappingExposure = 1.1;
  container.appendChild(renderer.domElement);

  const controls = new THREE.OrbitControls(camera, renderer.domElement);
  controls.enableDamping = true;
  controls.dampingFactor = 0.05;
  controls.maxDistance = 1500;
  controls.minDistance = 30;
  controls.target.set(0, 30, 0);

  // --- 3. LIGHTING & ENVIRONMENT ---
  const ambientLight = new THREE.AmbientLight(0x1e293b, 1.2);
  scene.add(ambientLight);

  const dirLight = new THREE.DirectionalLight(0xffffff, 2.0);
  dirLight.position.set(150, 300, 200);
  dirLight.castShadow = true;
  dirLight.shadow.mapSize.width = 2048;
  dirLight.shadow.mapSize.height = 2048;
  dirLight.shadow.camera.near = 10;
  dirLight.shadow.camera.far = 800;
  dirLight.shadow.camera.left = -200;
  dirLight.shadow.camera.right = 200;
  dirLight.shadow.camera.top = 200;
  dirLight.shadow.camera.bottom = -200;
  scene.add(dirLight);

  const cyanRimLight = new THREE.DirectionalLight(0x38bdf8, 1.8);
  cyanRimLight.position.set(-200, 150, -150);
  scene.add(cyanRimLight);

  const violetBackLight = new THREE.PointLight(0x8b5cf6, 2.5, 600);
  violetBackLight.position.set(0, 50, -220);
  scene.add(violetBackLight);

  // Studio Ground Grid
  const gridHelper = new THREE.GridHelper(1200, 60, 0x1e293b, 0x0f172a);
  gridHelper.position.y = -20;
  scene.add(gridHelper);

  // Ground plane shadow receiver
  const shadowPlaneGeo = new THREE.PlaneGeometry(1600, 1600);
  const shadowPlaneMat = new THREE.ShadowMaterial({ opacity: 0.4 });
  const shadowPlane = new THREE.Mesh(shadowPlaneGeo, shadowPlaneMat);
  shadowPlane.rotation.x = -Math.PI / 2;
  shadowPlane.position.y = -20.1;
  shadowPlane.receiveShadow = true;
  scene.add(shadowPlane);

  // --- 4. 3D MODELS CONSTRUCTION ---
  const rootGroup = new THREE.Group();
  scene.add(rootGroup);

  const hardwareGroup = new THREE.Group();
  rootGroup.add(hardwareGroup);

  const meshParts = {};
  const explodedVectors = {};

  // Standard materials
  const matChassis = new THREE.MeshStandardMaterial({
    color: 0x1e293b,
    roughness: 0.35,
    metalness: 0.25
  });

  const matPcbGreen = new THREE.MeshStandardMaterial({
    color: 0x065f46,
    roughness: 0.4,
    metalness: 0.3
  });

  const matPcbRed = new THREE.MeshStandardMaterial({
    color: 0x991b1b,
    roughness: 0.3,
    metalness: 0.2
  });

  const matPcbBlue = new THREE.MeshStandardMaterial({
    color: 0x1e40af,
    roughness: 0.35,
    metalness: 0.25
  });

  const matMetal = new THREE.MeshStandardMaterial({
    color: 0x94a3b8,
    roughness: 0.2,
    metalness: 0.8
  });

  const matGold = new THREE.MeshStandardMaterial({
    color: 0xf59e0b,
    roughness: 0.3,
    metalness: 0.7
  });

  const matGlowCyan = new THREE.MeshBasicMaterial({
    color: 0x38bdf8
  });

  // Helper: Build Three.js BufferGeometry from raw STL coordinates in assets_data.js
  function buildStlGeometry(stlKey) {
    if (!window.SHOWCASE_CAD || !window.SHOWCASE_CAD[stlKey]) return null;
    const item = window.SHOWCASE_CAD[stlKey];
    const geo = new THREE.BufferGeometry();
    const floatArr = new Float32Array(item.verts);
    geo.setAttribute('position', new THREE.BufferAttribute(floatArr, 3));
    geo.computeVertexNormals();
    return geo;
  }

  // A. Base Enclosure Frame
  const boxBottomGeo = new THREE.BoxGeometry(180, 24, 110);
  const boxBottomMesh = new THREE.Mesh(boxBottomGeo, matChassis);
  boxBottomMesh.position.set(0, 0, 0);
  boxBottomMesh.castShadow = true;
  boxBottomMesh.receiveShadow = true;
  hardwareGroup.add(boxBottomMesh);
  meshParts.boxBottom = boxBottomMesh;
  explodedVectors.boxBottom = new THREE.Vector3(0, -35, 0);

  // B. Enclosure Transparent Top Cover
  const boxTopGeo = new THREE.BoxGeometry(182, 35, 112);
  const matAcrylic = new THREE.MeshPhysicalMaterial({
    color: 0x38bdf8,
    transparent: true,
    opacity: 0.22,
    roughness: 0.1,
    transmission: 0.85,
    thickness: 2.0,
    ior: 1.45,
    depthWrite: false
  });
  const boxTopMesh = new THREE.Mesh(boxTopGeo, matAcrylic);
  boxTopMesh.position.set(0, 30, 0);
  hardwareGroup.add(boxTopMesh);
  meshParts.boxTop = boxTopMesh;
  explodedVectors.boxTop = new THREE.Vector3(0, 70, 0);

  // C. Raspberry Pi 4 Model
  const piGroup = new THREE.Group();
  piGroup.position.set(-25, 14, 0);

  const piPcbGeo = new THREE.BoxGeometry(90.9 * 0.9, 1.6, 62.0 * 0.9);
  const piPcbMesh = new THREE.Mesh(piPcbGeo, matPcbGreen);
  piPcbMesh.castShadow = true;
  piGroup.add(piPcbMesh);

  // Pi CPU BCM2711 & Metal Heatsink
  const cpuGeo = new THREE.BoxGeometry(16, 2, 16);
  const cpuMesh = new THREE.Mesh(cpuGeo, matMetal);
  cpuMesh.position.set(-8, 2, 4);
  piGroup.add(cpuMesh);

  // Pi USB Ports & Ethernet Block
  const usbBlockGeo = new THREE.BoxGeometry(18, 16, 32);
  const usbBlockMesh = new THREE.Mesh(usbBlockGeo, matMetal);
  usbBlockMesh.position.set(34, 9, -5);
  piGroup.add(usbBlockMesh);

  hardwareGroup.add(piGroup);
  meshParts.raspberry_pi = piGroup;
  explodedVectors.raspberry_pi = new THREE.Vector3(-45, 10, -20);

  // D. ESP32-S3 Microcontroller Module
  const espGroup = new THREE.Group();
  espGroup.position.set(45, 14, -20);

  const espPcbGeo = new THREE.BoxGeometry(63.5 * 0.8, 1.6, 28.0 * 0.8);
  const espPcbMesh = new THREE.Mesh(espPcbGeo, matPcbRed);
  espPcbMesh.castShadow = true;
  espGroup.add(espPcbMesh);

  // ESP32 Metal RF Shield Can
  const rfShieldGeo = new THREE.BoxGeometry(18, 3.5, 16);
  const rfShieldMesh = new THREE.Mesh(rfShieldGeo, matMetal);
  rfShieldMesh.position.set(-6, 2.5, 0);
  espGroup.add(rfShieldMesh);

  // USB CDC Micro/Type-C Port
  const espUsbGeo = new THREE.BoxGeometry(8, 4, 7);
  const espUsbMesh = new THREE.Mesh(espUsbGeo, matMetal);
  espUsbMesh.position.set(24, 2.5, 0);
  espGroup.add(espUsbMesh);

  hardwareGroup.add(espGroup);
  meshParts.esp32_s3 = espGroup;
  explodedVectors.esp32_s3 = new THREE.Vector3(50, 15, -30);

  // E. GPS NEO-6M Module & Ceramic Patch Antenna
  const gpsGroup = new THREE.Group();
  gpsGroup.position.set(45, 14, 25);

  const gpsPcbGeo = new THREE.BoxGeometry(36.2 * 0.8, 1.6, 26.0 * 0.8);
  const gpsPcbMesh = new THREE.Mesh(gpsPcbGeo, matPcbBlue);
  gpsPcbMesh.castShadow = true;
  gpsGroup.add(gpsPcbMesh);

  // Ceramic Patch Antenna (Square tan block with gold dot)
  const patchGeo = new THREE.BoxGeometry(22, 5, 22);
  const patchMat = new THREE.MeshStandardMaterial({ color: 0xd97706, roughness: 0.6 });
  const patchMesh = new THREE.Mesh(patchGeo, patchMat);
  patchMesh.position.set(0, 3.5, 0);
  gpsGroup.add(patchMesh);

  const goldDotGeo = new THREE.CylinderGeometry(1.5, 1.5, 0.4, 16);
  const goldDotMesh = new THREE.Mesh(goldDotGeo, matGold);
  goldDotMesh.position.set(0, 6.2, 0);
  gpsGroup.add(goldDotMesh);

  hardwareGroup.add(gpsGroup);
  meshParts.gps_module = gpsGroup;
  explodedVectors.gps_module = new THREE.Vector3(50, 15, 35);

  // F. INA219 Power Monitor Breakout
  const inaGroup = new THREE.Group();
  inaGroup.position.set(-65, 14, 30);
  const inaPcbGeo = new THREE.BoxGeometry(24, 1.6, 20);
  const inaPcbMesh = new THREE.Mesh(inaPcbGeo, matPcbBlue);
  inaGroup.add(inaPcbMesh);
  hardwareGroup.add(inaGroup);
  meshParts.ina219_sensor = inaGroup;
  explodedVectors.ina219_sensor = new THREE.Vector3(-60, 15, 40);

  // G. STL CAD Components from Desain_02_Ver_06
  const micAtasGeo = buildStlGeometry('Mic_atas.stl');
  if (micAtasGeo) {
    const micAtasMesh = new THREE.Mesh(micAtasGeo, matChassis);
    micAtasMesh.scale.set(0.6, 0.6, 0.6);
    micAtasMesh.position.set(0, 48, 0);
    micAtasMesh.rotation.x = Math.PI / 2;
    hardwareGroup.add(micAtasMesh);
    meshParts.micAtasCad = micAtasMesh;
    explodedVectors.micAtasCad = new THREE.Vector3(0, 95, 0);
  }

  const micCapGeo = buildStlGeometry('Mic_cap.stl');
  if (micCapGeo) {
    const micCapMesh = new THREE.Mesh(micCapGeo, matMetal);
    micCapMesh.scale.set(0.65, 0.65, 0.65);
    micCapMesh.position.set(0, 75, 0);
    hardwareGroup.add(micCapMesh);
    meshParts.micCapCad = micCapMesh;
    explodedVectors.micCapCad = new THREE.Vector3(0, 130, 0);
  }

  // H. Detailed Sound Detector Microphone Element
  const micGroup = new THREE.Group();
  micGroup.position.set(0, 52, 0);

  // Red PCB base matching user uploaded photo
  const micPcbGeo = new THREE.BoxGeometry(16, 2, 38);
  const micPcbMesh = new THREE.Mesh(micPcbGeo, matPcbRed);
  micPcbMesh.castShadow = true;
  micGroup.add(micPcbMesh);

  // Silver Condenser Cylinder Capsule
  const capsuleGeo = new THREE.CylinderGeometry(4.8, 4.8, 7, 24);
  const capsuleMat = new THREE.MeshStandardMaterial({ color: 0xe2e8f0, roughness: 0.2, metalness: 0.9 });
  const capsuleMesh = new THREE.Mesh(capsuleGeo, capsuleMat);
  capsuleMesh.position.set(0, 4.5, -10);
  micGroup.add(capsuleMesh);

  // Black acoustic felt face
  const feltGeo = new THREE.CylinderGeometry(4.6, 4.6, 0.5, 24);
  const feltMat = new THREE.MeshBasicMaterial({ color: 0x0f172a });
  const feltMesh = new THREE.Mesh(feltGeo, feltMat);
  feltMesh.position.set(0, 8.1, -10);
  micGroup.add(feltMesh);

  // LMV324 Op-Amp IC chip
  const icGeo = new THREE.BoxGeometry(6, 1.8, 12);
  const icMat = new THREE.MeshStandardMaterial({ color: 0x111827, roughness: 0.5 });
  const icMesh = new THREE.Mesh(icGeo, icMat);
  icMesh.position.set(0, 1.8, 3);
  micGroup.add(icMesh);

  hardwareGroup.add(micGroup);
  meshParts.mic_sensor = micGroup;
  explodedVectors.mic_sensor = new THREE.Vector3(0, 110, 0);

  // I. Left Side Display: Original Software Dashboard in 3D
  const origSwGroup = new THREE.Group();
  origSwGroup.position.set(-180, 50, 0);
  origSwGroup.rotation.y = Math.PI / 6;

  const origSwPillarGeo = new THREE.CylinderGeometry(3, 4, 60, 16);
  const origSwPillar = new THREE.Mesh(origSwPillarGeo, matChassis);
  origSwPillar.position.y = -25;
  origSwGroup.add(origSwPillar);

  const origSwBezelGeo = new THREE.BoxGeometry(120, 80, 4);
  const origSwBezel = new THREE.Mesh(origSwBezelGeo, matChassis);
  origSwGroup.add(origSwBezel);

  // Canvas Texture for Original Software Screen
  const origCanvas = document.createElement('canvas');
  origCanvas.width = 512;
  origCanvas.height = 340;
  const origCtx = origCanvas.getContext('2d');
  const origTexture = new THREE.CanvasTexture(origCanvas);
  const origScreenMat = new THREE.MeshBasicMaterial({ map: origTexture });
  const origScreenGeo = new THREE.PlaneGeometry(116, 76);
  const origScreenMesh = new THREE.Mesh(origScreenGeo, origScreenMat);
  origScreenMesh.position.z = 2.1;
  origSwGroup.add(origScreenMesh);

  rootGroup.add(origSwGroup);
  meshParts.original_software = origSwGroup;

  // J. Right Side Display: New Software Interactive Analytics in 3D
  const newSwGroup = new THREE.Group();
  newSwGroup.position.set(180, 55, 0);
  newSwGroup.rotation.y = -Math.PI / 6;

  const newSwPillarGeo = new THREE.CylinderGeometry(3, 4, 65, 16);
  const newSwPillar = new THREE.Mesh(newSwPillarGeo, matChassis);
  newSwPillar.position.y = -27.5;
  newSwGroup.add(newSwPillar);

  const newSwBezelGeo = new THREE.BoxGeometry(140, 95, 4);
  const newSwBezel = new THREE.Mesh(newSwBezelGeo, matChassis);
  newSwGroup.add(newSwBezel);

  // Canvas Texture for New Software Screen
  const newCanvas = document.createElement('canvas');
  newCanvas.width = 640;
  newCanvas.height = 420;
  const newCtx = newCanvas.getContext('2d');
  const newTexture = new THREE.CanvasTexture(newCanvas);
  const newScreenMat = new THREE.MeshBasicMaterial({ map: newTexture });
  const newScreenGeo = new THREE.PlaneGeometry(136, 91);
  const newScreenMesh = new THREE.Mesh(newScreenGeo, newScreenMat);
  newScreenMesh.position.z = 2.1;
  newSwGroup.add(newScreenMesh);

  rootGroup.add(newSwGroup);
  meshParts.new_software = newSwGroup;

  // --- 5. SIGNAL FLOW PARTICLE PIPELINE ---
  // Connects: Sound Wave -> Microphone -> ESP32 -> USB Cable -> Raspberry Pi -> Software
  const signalCurves = [
    // Sound wave in air to microphone
    new THREE.CatmullRomCurve3([
      new THREE.Vector3(0, 160, 60),
      new THREE.Vector3(0, 100, 20),
      new THREE.Vector3(0, 60, -10)
    ]),
    // Microphone to ESP32
    new THREE.CatmullRomCurve3([
      new THREE.Vector3(0, 52, 0),
      new THREE.Vector3(25, 30, -10),
      new THREE.Vector3(45, 16, -20)
    ]),
    // ESP32 to Raspberry Pi via USB line
    new THREE.CatmullRomCurve3([
      new THREE.Vector3(45, 16, -20),
      new THREE.Vector3(15, 20, -35),
      new THREE.Vector3(-15, 20, -30),
      new THREE.Vector3(-25, 16, 0)
    ]),
    // Raspberry Pi to Software Displays
    new THREE.CatmullRomCurve3([
      new THREE.Vector3(-25, 20, 0),
      new THREE.Vector3(-100, 45, 10),
      new THREE.Vector3(-180, 50, 0)
    ]),
    new THREE.CatmullRomCurve3([
      new THREE.Vector3(-25, 20, 0),
      new THREE.Vector3(80, 45, 20),
      new THREE.Vector3(180, 55, 0)
    ])
  ];

  // Cable Meshes
  signalCurves.forEach(curve => {
    const tubeGeo = new THREE.TubeGeometry(curve, 32, 1.2, 8, false);
    const tubeMat = new THREE.MeshStandardMaterial({
      color: 0x0284c7,
      roughness: 0.5,
      transparent: true,
      opacity: 0.4
    });
    const tubeMesh = new THREE.Mesh(tubeGeo, tubeMat);
    hardwareGroup.add(tubeMesh);
  });

  // Animated Signal Pulse Particles
  const pulseParticles = [];
  const pulseGeo = new THREE.SphereGeometry(2.0, 12, 12);
  const pulseMat = new THREE.MeshBasicMaterial({ color: 0x38bdf8 });

  for (let i = 0; i < 18; i++) {
    const pMesh = new THREE.Mesh(pulseGeo, pulseMat);
    scene.add(pMesh);
    pulseParticles.push({
      mesh: pMesh,
      curveIndex: i % signalCurves.length,
      progress: (i * 0.15) % 1.0,
      speed: 0.006 + Math.random() * 0.003
    });
  }

  // --- 6. 3D INTERACTIVE HOTSPOTS ---
  const hotspotsData = [
    { id: "mic_sensor", name: "Microphone", pos: new THREE.Vector3(0, 68, 0) },
    { id: "esp32_s3", name: "ESP32-S3", pos: new THREE.Vector3(45, 26, -20) },
    { id: "raspberry_pi", name: "Raspberry Pi 4", pos: new THREE.Vector3(-25, 26, 0) },
    { id: "gps_module", name: "NEO-6M GPS", pos: new THREE.Vector3(45, 26, 25) },
    { id: "ina219_sensor", name: "INA219 Power", pos: new THREE.Vector3(-65, 26, 30) }
  ];

  const hotspotElements = [];
  hotspotsData.forEach(h => {
    const el = document.createElement('div');
    el.className = 'hotspot-pill';
    el.innerHTML = `<span class="hotspot-dot"></span><span>${h.name}</span>`;
    el.addEventListener('click', () => openComponentModal(h.id));
    document.body.appendChild(el);
    hotspotElements.push({ el, pos: h.pos });
  });

  function updateHotspotsPosition() {
    const halfW = window.innerWidth / 2;
    const halfH = window.innerHeight / 2;
    const tempV = new THREE.Vector3();

    hotspotElements.forEach(h => {
      tempV.copy(h.pos);
      tempV.project(camera);

      // Check if behind camera
      if (tempV.z > 1) {
        h.el.style.display = 'none';
        return;
      }

      h.el.style.display = 'flex';
      const screenX = (tempV.x * halfW) + halfW;
      const screenY = -(tempV.y * halfH) + halfH;
      h.el.style.left = `${screenX}px`;
      h.el.style.top = `${screenY}px`;
    });
  }

  // --- 7. DYNAMIC 2D CANVAS DASHBOARDS ON 3D SCREENS ---
  function updateScreenCanvases() {
    // A. Original Software Screen (Fixed Matplotlib style, red/blue line charts, terminal log)
    origCtx.fillStyle = "#0c1322";
    origCtx.fillRect(0, 0, 512, 340);

    // Title Bar
    origCtx.fillStyle = "#1e293b";
    origCtx.fillRect(0, 0, 512, 32);
    origCtx.fillStyle = "#94a3b8";
    origCtx.font = "bold 12px monospace";
    origCtx.fillText("Software/main.py — Original Matplotlib & MQTT Superloop", 12, 20);

    // Plot Frame
    origCtx.fillStyle = "#070b14";
    origCtx.fillRect(16, 46, 480, 160);
    origCtx.strokeStyle = "#334155";
    origCtx.lineWidth = 1;
    origCtx.strokeRect(16, 46, 480, 160);

    // Grid lines
    origCtx.strokeStyle = "#1e293b";
    origCtx.beginPath();
    for (let y = 70; y < 200; y += 30) {
      origCtx.moveTo(16, y); origCtx.lineTo(496, y);
    }
    origCtx.stroke();

    // Red Line: Unweighted Leq
    origCtx.strokeStyle = "#ef4444";
    origCtx.lineWidth = 2;
    origCtx.beginPath();
    const scenario = window.SHOWCASE_SCENARIOS[state.activeScenarioKey];
    const baseLeq = scenario ? scenario.leq_z : 75;
    for (let x = 20; x < 490; x += 15) {
      const noise = (Math.sin(x * 0.05 + state.time * 2) * 4) + (Math.cos(x * 0.1) * 3);
      const yVal = 180 - ((baseLeq + noise - 40) * 2.2);
      if (x === 20) origCtx.moveTo(x, yVal);
      else origCtx.lineTo(x, yVal);
    }
    origCtx.stroke();

    // Terminal Diagnostics Text
    origCtx.fillStyle = "#10b981";
    origCtx.font = "11px monospace";
    origCtx.fillText(`[LEQ DIAGNOSTIC] RMS: ${(baseLeq * 12.4).toFixed(1)} | Leq: ${baseLeq.toFixed(1)} dB`, 20, 230);
    origCtx.fillStyle = "#94a3b8";
    origCtx.fillText(`[MQTT] Published QoS 1 to kebisingan/alat1 (size: 422 bytes)`, 20, 250);
    origCtx.fillStyle = "#f59e0b";
    origCtx.fillText(`[LIMITATION] Queue unbounded, missing GPS lock, unverified dB offset`, 20, 275);
    origCtx.fillStyle = "#64748b";
    origCtx.fillText(`Scheduled plot: plot_30s.png generated every 30s`, 20, 305);

    origTexture.needsUpdate = true;

    // B. New Software Screen (Modern dark UI, 31 band spectrum, soundscape cell summary)
    newCtx.fillStyle = "#090d16";
    newCtx.fillRect(0, 0, 640, 420);

    // Header Bar
    newCtx.fillStyle = "#0f172a";
    newCtx.fillRect(0, 0, 640, 40);
    newCtx.fillStyle = "#38bdf8";
    newCtx.font = "bold 14px sans-serif";
    newCtx.fillText("SUARA New_Software — Modular Acoustic Engine & Survey", 16, 25);
    newCtx.fillStyle = "#10b981";
    newCtx.font = "bold 11px monospace";
    newCtx.fillText("PASS: 75/75 TESTS", 500, 25);

    // Metrics mini cards
    newCtx.fillStyle = "#162032";
    newCtx.fillRect(16, 52, 190, 65);
    newCtx.fillRect(222, 52, 190, 65);
    newCtx.fillRect(430, 52, 194, 65);

    newCtx.fillStyle = "#94a3b8";
    newCtx.font = "10px sans-serif";
    newCtx.fillText("LAeq,1s (A-WEIGHTED)", 24, 70);
    newCtx.fillText("LZeq,1s (Z-WEIGHTED)", 230, 70);
    newCtx.fillText("SOUNDSCAPE GRID", 438, 70);

    const curLaeq = scenario ? (scenario.leq_a + (state.stimulusGain > 1 ? 6 * Math.log2(state.stimulusGain) : 0)).toFixed(1) : "67.4";
    const curLzeq = scenario ? (scenario.leq_z + (state.stimulusGain > 1 ? 6 * Math.log2(state.stimulusGain) : 0)).toFixed(1) : "78.2";

    newCtx.fillStyle = "#38bdf8";
    newCtx.font = "bold 22px monospace";
    newCtx.fillText(`${curLaeq} dBA`, 24, 100);
    newCtx.fillStyle = "#f8fafc";
    newCtx.fillText(`${curLzeq} dBZ`, 230, 100);
    newCtx.fillStyle = "#10b981";
    newCtx.fillText("12 OBS CELLS", 438, 100);

    // 31-Band Mini Spectrum on Screen
    newCtx.fillStyle = "#0d1527";
    newCtx.fillRect(16, 130, 608, 140);
    newCtx.strokeStyle = "rgba(56,189,248,0.2)";
    newCtx.strokeRect(16, 130, 608, 140);

    const bands = scenario ? scenario.bands_a : [];
    const barWidth = 16;
    for (let b = 0; b < 31; b++) {
      const val = bands[b] || (40 + Math.sin(b * 0.4 + state.time * 3) * 20);
      const scaledH = Math.max(4, Math.min(120, (val - 15) * 1.5));
      const bx = 22 + (b * 19.2);
      const by = 260 - scaledH;

      newCtx.fillStyle = b === 17 ? "#f59e0b" : "#38bdf8";
      newCtx.fillRect(bx, by, barWidth, scaledH);
    }

    newCtx.fillStyle = "#64748b";
    newCtx.font = "10px monospace";
    newCtx.fillText("20Hz                                    1kHz                                   20kHz", 22, 285);

    // Coarse-Cell Soundscape Table Snippet
    newCtx.fillStyle = "#162032";
    newCtx.fillRect(16, 305, 608, 100);
    newCtx.fillStyle = "#38bdf8";
    newCtx.font = "bold 11px sans-serif";
    newCtx.fillText("soundscape.py — Coarse Hashed Geo-Grid Energy Average (ISO/TS 12913-2)", 26, 325);

    newCtx.fillStyle = "#cbd5e1";
    newCtx.font = "11px monospace";
    newCtx.fillText("CELL_ID    APPROX COORD       INTERVALS   DURATION   LAeq (ENERGY SUM)", 26, 350);
    newCtx.fillStyle = "#94a3b8";
    newCtx.fillText("CELL_104   12.345°, 45.679°   14 Fixes    14.0 min   68.2 dBA (Profile Applied)", 26, 370);
    newCtx.fillText("CELL_105   12.347°, 45.681°   08 Fixes    08.0 min   71.5 dBA (Profile Applied)", 26, 390);

    newTexture.needsUpdate = true;
  }

  // --- 8. UI TELEMETRY & SPECTRUM SYNC ---
  const elSpectrumBars = document.getElementById('spectrum-bars');
  const elMetricLaeq = document.getElementById('metric-laeq');
  const elMetricLzeq = document.getElementById('metric-lzeq');
  const elMetricLceq = document.getElementById('metric-lceq');
  const elMqttPreview = document.getElementById('mqtt-payload-preview');
  const elActiveScenarioBadge = document.getElementById('active-scenario-badge');

  // Build 31 DOM bars for Right Sidebar
  elSpectrumBars.innerHTML = '';
  const domBars = [];
  for (let i = 0; i < 31; i++) {
    const bar = document.createElement('div');
    bar.className = 'spectrum-bar';
    bar.title = `Band ${i}: ${window.SHOWCASE_SCENARIOS.traffic_arterial.freqs[i]} Hz`;
    elSpectrumBars.appendChild(bar);
    domBars.push(bar);
  }

  function updateDomTelemetry() {
    const scenario = window.SHOWCASE_SCENARIOS[state.activeScenarioKey];
    if (!scenario) return;

    const gainFactor = state.stimulusGain;
    const gainDb = 20 * Math.log10(gainFactor);

    const laeq = (scenario.leq_a + gainDb).toFixed(1);
    const lzeq = (scenario.leq_z + gainDb).toFixed(1);
    const lceq = (scenario.leq_c + gainDb).toFixed(1);

    elMetricLaeq.textContent = laeq;
    elMetricLzeq.textContent = lzeq;
    elMetricLceq.textContent = lceq;

    // Update spectrum heights
    const activeBands = state.activeWeighting === 'A' ? scenario.bands_a : (state.activeWeighting === 'C' ? scenario.bands_c : scenario.bands_z);
    domBars.forEach((bar, idx) => {
      const val = (activeBands[idx] || 40) + gainDb + (Math.sin(state.time * 4 + idx) * 0.8);
      const heightPercent = Math.max(5, Math.min(100, ((val - 15) / 85) * 100));
      bar.style.height = `${heightPercent}%`;
    });

    // Update live MQTT snapshot string
    const samplePayload = {
      no_dev: "dev_001",
      tanda: Math.floor(state.time),
      leq_total_weighted_a: parseFloat(laeq),
      leq_total_weighted_c: parseFloat(lceq),
      calib_mode: 0,
      leq_total: parseFloat(lzeq),
      lat: 12.345678,
      lon: 45.678912,
      gps_valid: true,
      batt: 3.98,
      freq_00020: (activeBands[0] + gainDb).toFixed(1),
      freq_01000: (activeBands[17] + gainDb).toFixed(1),
      freq_20000: (activeBands[30] + gainDb).toFixed(1)
    };
    elMqttPreview.textContent = JSON.stringify(samplePayload, null, 2);
  }

  // --- 9. INTERACTIVE CONTROLS & EVENT LISTENERS ---
  const scenarioSelect = document.getElementById('scenario-select');
  scenarioSelect.addEventListener('change', (e) => {
    state.activeScenarioKey = e.target.value;
    const scenario = window.SHOWCASE_SCENARIOS[state.activeScenarioKey];
    elActiveScenarioBadge.textContent = `SIGNAL: ${scenario.title.toUpperCase()}`;
    updateDomTelemetry();
  });

  const gainSlider = document.getElementById('gain-slider');
  const gainValLabel = document.getElementById('gain-val');
  gainSlider.addEventListener('input', (e) => {
    state.stimulusGain = parseFloat(e.target.value);
    const db = (20 * Math.log10(state.stimulusGain)).toFixed(1);
    gainValLabel.textContent = `${state.stimulusGain.toFixed(2)}x (${db >= 0 ? '+' : ''}${db} dB)`;
    updateDomTelemetry();
  });

  // Exploded View Button
  const btnExplode = document.getElementById('btn-explode');
  btnExplode.addEventListener('click', () => {
    state.exploded = !state.exploded;
    btnExplode.classList.toggle('active', state.exploded);
  });

  // Transparent Housing Button
  const btnXray = document.getElementById('btn-xray');
  btnXray.addEventListener('click', () => {
    state.xray = !state.xray;
    btnXray.classList.toggle('active', state.xray);
    matChassis.transparent = state.xray;
    matChassis.opacity = state.xray ? 0.35 : 1.0;
  });

  // Signal Flow Toggle Button
  const btnSignalFlow = document.getElementById('btn-signal-flow');
  btnSignalFlow.addEventListener('click', () => {
    state.signalFlow = !state.signalFlow;
    btnSignalFlow.classList.toggle('active', state.signalFlow);
    pulseParticles.forEach(p => p.mesh.visible = state.signalFlow);
  });

  // Camera Reset Button
  const btnResetCam = document.getElementById('btn-reset-cam');
  btnResetCam.addEventListener('click', () => {
    goToScene(state.currentScene);
  });

  // Navigation Scenes Buttons
  const sceneBtns = document.querySelectorAll('.scene-btn');
  sceneBtns.forEach(btn => {
    btn.addEventListener('click', () => {
      const idx = parseInt(btn.getAttribute('data-scene'), 10);
      goToScene(idx);
    });
  });

  document.getElementById('btn-prev-scene').addEventListener('click', () => {
    const prev = (state.currentScene - 1 + SCENE_CONFIGS.length) % SCENE_CONFIGS.length;
    goToScene(prev);
  });

  document.getElementById('btn-next-scene').addEventListener('click', () => {
    const next = (state.currentScene + 1) % SCENE_CONFIGS.length;
    goToScene(next);
  });

  // Smooth Camera Animation to Target Scene
  let targetCamPos = { ...SCENE_CONFIGS[0].camPos };
  let targetControlsTarget = { ...SCENE_CONFIGS[0].target };

  function goToScene(index) {
    state.currentScene = index;
    const cfg = SCENE_CONFIGS[index];

    sceneBtns.forEach((b, i) => b.classList.toggle('active', i === index));

    targetCamPos = { ...cfg.camPos };
    targetControlsTarget = { ...cfg.target };

    document.getElementById('scene-step-tag').textContent = `Scene 0${index + 1} / ${cfg.title.split(':')[1] || 'Overview'}`;
    document.getElementById('scene-step-title').textContent = cfg.subtitle;
    document.getElementById('scene-step-desc').textContent = cfg.desc;

    // Special scene-triggered modes
    if (index === 1) { // Hardware inspection
      state.exploded = true;
      btnExplode.classList.add('active');
    } else if (index === 5) { // Comparison mode
      state.exploded = false;
      btnExplode.classList.remove('active');
      openComparisonModal();
    }
  }

  // Modal Dialogs
  const modal = document.getElementById('component-modal');
  const modalTitle = document.getElementById('modal-title');
  const modalLayerTag = document.getElementById('modal-layer-tag');
  const modalBody = document.getElementById('modal-body');
  const modalCloseBtn = document.getElementById('modal-close-btn');

  modalCloseBtn.addEventListener('click', () => {
    modal.style.display = 'none';
  });

  function openComponentModal(compKey) {
    const info = COMPONENTS_INFO[compKey];
    if (!info) return;

    modalLayerTag.textContent = info.layer.toUpperCase();
    modalTitle.textContent = info.name;

    let specsHtml = info.specs.map(s => `<li>${s}</li>`).join('');
    let imageHtml = '';
    if (compKey === 'mic_sensor' && window.SHOWCASE_MIC_IMAGE) {
      imageHtml = `<div style="text-align:center; margin:10px 0;"><img src="${window.SHOWCASE_MIC_IMAGE}" alt="Microphone Sound Detector Module" style="max-width:100%; max-height:160px; border-radius:6px; border:1px solid rgba(255,255,255,0.15);"></div>`;
    }

    modalBody.innerHTML = `
      <p>${info.desc}</p>
      ${imageHtml}
      <div style="background:rgba(15,23,42,0.6); padding:10px 14px; border-radius:6px; border:1px solid rgba(255,255,255,0.08);">
        <strong style="color:var(--cyan-bright); font-size:11px; text-transform:uppercase;">Technical Specifications</strong>
        <ul style="margin:6px 0 0 16px; padding:0; font-size:11px; color:#94a3b8;">
          ${specsHtml}
        </ul>
      </div>
    `;
    modal.style.display = 'block';
  }

  function openComparisonModal() {
    modalLayerTag.textContent = "SIDE-BY-SIDE ARCHITECTURAL AUDIT";
    modalTitle.textContent = "Original vs. New Software Verification";

    modalBody.innerHTML = `
      <div class="comparison-container">
        <div class="comp-col">
          <span class="comp-tag tag-legacy">ORIGINAL IMPLEMENTATION (Software/)</span>
          <ul style="font-size:11px; line-height:1.6; margin-left:14px; color:#cbd5e1;">
            <li><strong>Monolithic Script:</strong> Single 780-line main.py handling audio, GPS, analysis, and plotting.</li>
            <li><strong>Unbounded Queues:</strong> Raw multiprocessing queue (Queue()) causing memory bloat and silent packet loss.</li>
            <li><strong>Matplotlib Blocking:</strong> Direct PNG rendering on analysis thread causing latency spikes.</li>
            <li><strong>GPS Concurrency:</strong> Unsynchronized shared GPS state with potential race conditions.</li>
            <li><strong>No Calibration Profile:</strong> Arithmetic averaging assumption; no independent band validation.</li>
          </ul>
        </div>
        <div class="comp-col highlight">
          <span class="comp-tag tag-modern">CURRENT IMPLEMENTATION (New_Software/)</span>
          <ul style="font-size:11px; line-height:1.6; margin-left:14px; color:#cbd5e1;">
            <li><strong>Modular Architecture:</strong> Separated into core/, hardware/, geolocation/, services/, and ui/.</li>
            <li><strong>Bounded RingBuffer:</strong> Strictly bounded queue (50 raw / 20 results) with explicit drop telemetry.</li>
            <li><strong>Headless UI Engine:</strong> Dedicated scheduled background renderer (ui/plotting.py) with figure cleanup.</li>
            <li><strong>Locked GPS State:</strong> Thread-safe shared state; sensitive exact coordinates sanitized from logs.</li>
            <li><strong>Soundscape & Calibration:</strong> IEC 61672 energy-domain averaging, 31-band profile checks, and coarse cell hash.</li>
          </ul>
        </div>
      </div>
      <div style="margin-top:10px; font-size:11px; color:#10b981; font-family:var(--font-mono);">
        ✓ Verified by 75 regression tests in New_Software/tests/ (Pin mapping & token baseline preserved).
      </div>
    `;
    modal.style.display = 'block';
  }

  // --- 10. ANIMATION & RENDER LOOP ---
  const clock = new THREE.Clock();

  function animate() {
    requestAnimationFrame(animate);

    const delta = clock.getDelta();
    state.time += delta;

    // Smooth Camera Transition
    camera.position.x += (targetCamPos.x - camera.position.x) * 0.05;
    camera.position.y += (targetCamPos.y - camera.position.y) * 0.05;
    camera.position.z += (targetCamPos.z - camera.position.z) * 0.05;

    controls.target.x += (targetControlsTarget.x - controls.target.x) * 0.05;
    controls.target.y += (targetControlsTarget.y - controls.target.y) * 0.05;
    controls.target.z += (targetControlsTarget.z - controls.target.z) * 0.05;
    controls.update();

    // Subtle gentle float animation for hardware unit
    hardwareGroup.rotation.y = Math.sin(state.time * 0.3) * 0.05;

    // Exploded View Assembly Interpolation
    for (const [key, mesh] of Object.entries(meshParts)) {
      const vec = explodedVectors[key];
      if (vec) {
        const factor = state.exploded ? 1.0 : 0.0;
        mesh.position.x += ((state.exploded ? vec.x : 0) - mesh.position.x) * 0.08;
        mesh.position.y += ((state.exploded ? vec.y : 0) - mesh.position.y) * 0.08;
        mesh.position.z += ((state.exploded ? vec.z : 0) - mesh.position.z) * 0.08;
      }
    }

    // Signal Flow Particle Pulses along 3D cables
    if (state.signalFlow) {
      pulseParticles.forEach(p => {
        p.progress += p.speed;
        if (p.progress > 1.0) p.progress = 0.0;
        const curve = signalCurves[p.curveIndex];
        const point = curve.getPointAt(p.progress);
        p.mesh.position.copy(point);
      });
    }

    // Update 3D screen textures and DOM Telemetry
    if (Math.floor(state.time * 30) % 3 === 0) {
      updateScreenCanvases();
      updateDomTelemetry();
    }

    // Update 2D DOM Hotspots in 3D projection
    updateHotspotsPosition();

    renderer.render(scene, camera);
  }

  window.addEventListener('resize', () => {
    camera.aspect = window.innerWidth / window.innerHeight;
    camera.updateProjectionMatrix();
    renderer.setSize(window.innerWidth, window.innerHeight);
    renderer.setPixelRatio(Math.min(window.devicePixelRatio, 2));
  });

  // Start animation loop
  animate();
  goToScene(0);

})();

