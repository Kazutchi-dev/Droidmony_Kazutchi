# Tensor G5 / PowerVR bring-up (experimental)
This branch starts from the Pixel G4 Android Vulkan bridge. It recognizes Tensor G5 and keeps native PowerVR memory type indices rather than injecting the Mali-only external-host-memory types. Mapped memory uses the existing shared staging copy transport. The build can omit Lavapipe using PIXEL=1 PIXEL_GPU_ONLY=1, so a GPU-only APK can be assembled separately.

**Not yet a working HarmonyOS GPU port.** The existing OHOS image path still depends on DMA-BUF import, DRM modifiers, sync FD and rasterization-order attachment access. AHardwareBuffer interop and shader compatibility need further work and device validation. Never pretend missing Vulkan extensions are present. Earlier G4 prototypes rebooted the whole phone. Do not treat this branch as safe for routine use until the isolated tests and boot have been validated on Tensor G5.

## PVR 2: actual Pixel 10 Pro results and second experiment

The first on-device probe reported PowerVR D-Series DXT-48-1536 MC1 (0x1010), Vulkan 1.4, six existing DMA-BUF / modifier / synchronization / push-descriptor extensions present, external host pointer and ROAA absent, and GPU buffer fill/readback PASS. The old "AHardwareBuffer image bridge not implemented" message was imprecise: ROAA was the failed extension gate, not a proven image import failure.

PVR 2 uses the upstream Skia renderer option with blur disabled and does not force ROAA on unsupported drivers. A new isolated image test requires actual Android display-buffer allocation, linear DMA-BUF Vulkan import, GPU color clear and CPU readback before attempting HarmonyOS boot. This does not establish general image compatibility or a complete Skia boot. Stop on any unexpected failure or device instability.

PVR 2 has a separate package ID (moe.n4tsu.ash.pixel.pvr2) because CI 1 used a one-off signing key that was not retained. It will not replace or erase the first app; firmware is in app-private storage and may need a separate installation. No signing key is committed or published.

## PVR 3 onward: permanent app identity

The updateable build uses `moe.n4tsu.ash.pixel.pvr` and monotonically increasing workflow run numbers as versionCode. PVR 1 and 2 used discarded ephemeral keys. Their APK hashes cannot recover those private keys. Keep both old installations intact if they contain data; PVR 3 is a one-time separate install.

Before the workflow runs, the owner must configure the Actions secret `PVR_SIGNING_BUNDLE`: one line consisting of the keystore password, a colon, and the base64-encoded PKCS12 keystore with alias `droidmony`. Keep a separate private offline backup. The expected public certificate SHA-256 is `e6b71d4b0c8891f690fc63e1bddbd5f010b5ab97acd7640bfdc7c6c3d94cb975`. The preflight rejects missing or incorrect keys; final signing occurs in a fresh runner without repository checkout. Only the final `droidmony-powervr-updateable` artifact is intended for installation; the internal intermediate is not. No private signing material is committed, logged, cached or uploaded as an Actions artifact.

## PVR 6: partial UI visible on Tensor G5

The user's fixed-signature PVR build reached the HarmonyOS setup screen, but parts of the UI/background were missing. This is not proof of complete rendering. PVR 6 removes implicit ROAA pipeline flags from Android devices without the enabled feature, retains valid Vulkan render-area granularity on that path, aligns the direct DMA-BUF image import with the dedicated allocation used by the isolated test, and merges coherent staging bytes against a shadow to avoid replacing pending guest writes at readback or uploading unchanged stale bytes. Shadow merging is not a complete replacement for native coherent shared mappings; execution synchronization and GPU-written host reads still need on-device testing. The existing GPU-only configuration, app ID and signing certificate are unchanged. The diagnostic ZIP includes the probe result. For remaining issues, save all logs from the container's Logs page.

## PVR 7: native YUV layout negotiation

Four on-device log segments contain 650 instances of format 1000156003 (NV12-compatible 8-bit YUV420) image creation failing with VK_ERROR_INVALID_DRM_FORMAT_MODIFIER_PLANE_LAYOUT_EXT at 1080x2340 and 1260x2844. RGBA GPU fill and the isolated DMA-BUF readback passed. The new allocator obtains a driver-selected layout for YUV using modifier-list or native linear image creation, verifies explicit layout creation where applicable, and carries the validated UV offset and mode in BufferHandle. Camera, OMX and Vulkan imports share that offset; RGB and other GPU paths are unchanged. If the driver cannot produce a compatible single-stride two-plane layout, the prior path remains with extended error logging. The layout query does not prove successful rendering or import of every YUV allocation on-device. Fixed app ID and signing certificate remain unchanged.

## PVR 11: conservative performance pass

User reported about 3 FPS on PVR 10. No PVR 10 performance log has been provided yet, so the bottleneck is not proven. Use page-sized clean-region comparisons and bulk readback rather than per-cache-line comparisons, retain the byte-level dirty merge on modified pages, cache native YUV layout responses within each guest process, and enable existing bridge timing counters with a five-second reporting interval. Synchronization points, resolution settings, GPU renderer, app ID and signing key remain unchanged. Compare PixelVk perf logs (hostUs, syncUs, submits, packet counts, MB scanned) and actual FPS after update. These changes do not guarantee any particular on-device frame rate.
