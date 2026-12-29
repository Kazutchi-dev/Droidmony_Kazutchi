# Tensor G5 / PowerVR bring-up (experimental)
This branch starts from the Pixel G4 Android Vulkan bridge. It recognizes Tensor G5 and keeps native PowerVR memory type indices rather than injecting the Mali-only external-host-memory types. Mapped memory uses the existing shared staging copy transport. The build can omit Lavapipe using PIXEL=1 PIXEL_GPU_ONLY=1, so a GPU-only APK can be assembled separately.

**Not yet a working HarmonyOS GPU port.** The existing OHOS image path still depends on DMA-BUF import, DRM modifiers, sync FD and rasterization-order attachment access. AHardwareBuffer interop and shader compatibility need further work and device validation. Never pretend missing Vulkan extensions are present. Earlier G4 prototypes rebooted the whole phone. Do not treat this branch as safe for routine use until the isolated tests and boot have been validated on Tensor G5.

## PVR 2: actual Pixel 10 Pro results and second experiment

The first on-device probe reported PowerVR D-Series DXT-48-1536 MC1 (0x1010), Vulkan 1.4, six existing DMA-BUF / modifier / synchronization / push-descriptor extensions present, external host pointer and ROAA absent, and GPU buffer fill/readback PASS. The old "AHardwareBuffer image bridge not implemented" message was imprecise: ROAA was the failed extension gate, not a proven image import failure.

PVR 2 uses the upstream Skia renderer option with blur disabled and does not force ROAA on unsupported drivers. A new isolated image test requires actual Android display-buffer allocation, linear DMA-BUF Vulkan import, GPU color clear and CPU readback before attempting HarmonyOS boot. This does not establish general image compatibility or a complete Skia boot. Stop on any unexpected failure or device instability.

PVR 2 has a separate package ID (moe.n4tsu.ash.pixel.pvr2) because CI 1 used a one-off signing key that was not retained. It will not replace or erase the first app; firmware is in app-private storage and may need a separate installation. No signing key is committed or published.
