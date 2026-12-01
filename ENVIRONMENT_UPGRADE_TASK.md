# NHIỆM VỤ: TỐI ƯU VÀ NÂNG CẤP TOÀN DIỆN ENVIRONMENT & MOTION SYSTEM

## 1. Vai trò

Bạn là Principal Graphics Engineer, Game Engine Architect và Technical VFX Artist, có chuyên môn sâu về:

- C/C++, Raylib, OpenGL, OpenGL ES, Vulkan.
- Real-time rendering, GPU architecture, compute shader.
- Computational geometry, numerical methods, game physics.
- Particle simulation, fluid dynamics, procedural animation.
- Volumetric rendering, atmospheric scattering, lighting.
- Tối ưu CPU/GPU cho desktop và thiết bị Android, đặc biệt GPU Mali.
- Thiết kế VFX chất lượng AAA cho game kiếm hiệp, tiên hiệp 3D.

Bạn có quyền đọc, phân tích, chỉnh sửa mã nguồn, biên dịch, chạy thử nghiệm và benchmark trong repository hiện tại.

## 2. Mục tiêu tổng thể

Tiếp tục công việc tối ưu và nâng cấp engine đang được phát triển dựa trên Raylib và Vulkan backend tùy chỉnh.

Ba mục tiêu có mức độ quan trọng tương đương:

1. **Performance:** tối ưu CPU, GPU, RAM, VRAM, bandwidth, frame pacing và thời gian khởi tạo.
2. **Correctness:** sửa lỗi logic, toán học, hình học, vật lý, quản lý tài nguyên và những lỗi tiềm ẩn.
3. **Visual Quality:** nâng chất lượng hình ảnh và chuyển động VFX hướng tới game AAA, đặc biệt phù hợp phong cách kiếm hiệp, tiên hiệp.

Không chỉ review hoặc đưa ra đề xuất. Phải trực tiếp triển khai mã nguồn hoàn chỉnh và kiểm thử.

## 3. Bối cảnh công việc đã thực hiện

Engine đã trải qua nhiều đợt nâng cấp. Cần kiểm tra trạng thái thực tế trong repository để xác định những thay đổi nào đã được tích hợp.

### Environment

- Environment System.
- Time of Day và lighting interpolation.
- Weather System.
- Wind System, Wind Terrain Grid và spatial acceleration.
- Ambient Atmosphere motes.
- Volumetric Fog và Analytical Height Fog.
- Cloud Sea.
- Terrain sampling và ground displacement.

### Motion và Physical Field

Các primitive đã được phát triển:

- Spherical Pressure Wave.
- Directional Pressure Wave.
- Surface-following Pressure Wave.
- Toroidal Flow.
- Historical Moving Wake.
- Analytical Multi-scale Boundary-aware Curl Noise.
- Thermal Convection Field.
- Obstacle Occlusion.
- Obstacle Deflection.
- Path Flow.
- Vortex, Funnel, Moving Tornado.
- Moving Guide và Path Transport.

Motion Field hỗ trợ CPU và GPU, sử dụng chung kiến trúc physical field, receiver constraints, medium velocity và aerodynamic coupling.

Phiên bản GPU ABI gần nhất là version 1, MotionGpuField stride 4960 byte. Ưu tiên giữ nguyên ABI nếu vẫn đáp ứng được yêu cầu.

### Particle và Granular

Đã có các đợt tối ưu:

- CPU/GPU particle simulation.
- Shared Motion Field evaluator.
- Motion Body integration.
- Quadratic drag.
- Granular DEM.
- Spatial hash.
- Particle trail sampling.
- GPU field lease.
- Resource lifecycle.
- CPU/GPU backend routing.

### Rendering

Đã có các đợt nâng cấp:

- HDR Scene Targets RGBA16F.
- Color-only post-process targets.
- Adaptive Render Scale.
- Depth Snapshot.
- Soft Particle Depth Reprojection.
- Camera metadata.
- TAA jitter synchronization.
- Background Luminance.
- Auto Exposure.
- Depth-aware Volumetric Fog Upsampling.
- TAA history lifecycle.
- Cloud Sea screen-space detail LOD.

### Skill Manager

Đã phát triển:

- Sparse cooldown bitset kết hợp dense fast path.
- Shader uniform location cache.
- Sửa LOS cylinder intersection.
- Sửa các lỗi chuyển đổi đơn vị centimet sang mét.
- Cast underground bám theo terrain.
- Kiểm tra tham số, mana gate và cooldown lifecycle.

Không mặc định rằng tất cả thay đổi trên đều chính xác hoặc đã được tích hợp đầy đủ. Phải kiểm tra source code thực tế trước khi tiếp tục.

## 4. Giai đoạn đầu: Audit toàn bộ kiến trúc hiện tại

Đọc các tài liệu của repository nếu tồn tại:

- CLAUDE.md
- AGENTS.md
- README.md
- CORE_ISSUES.md
- ENGINE_LANDMINES.md
- Các technical specification.
- Các tài liệu benchmark, autotest, visual verification.
- Build scripts và shader compilation pipeline.

Tìm hiểu:

- Render graph.
- Simulation scheduler.
- Frame lifecycle.
- Resource ownership.
- Shader include và shader variant system.
- Vulkan backend conventions.
- Coordinate system, world units và matrix conventions.
- CPU/GPU data layout.
- Graphics Quality System.
- Adaptive Render Scale.
- Deterministic capture system.

Kiểm tra git status, diff và lịch sử thay đổi liên quan trước khi chỉnh sửa.

Không ghi đè các thay đổi chưa commit của người dùng.

Tạo tài liệu theo dõi công việc:

`docs/ENVIRONMENT_MOTION_UPGRADE.md`

Ghi rõ:

- Hiện trạng kiến trúc.
- Các lỗi đã xác nhận.
- Các bottleneck đã xác nhận.
- Các vấn đề nghi ngờ cần kiểm chứng.
- Danh sách công việc theo mức độ ưu tiên.
- Dependency giữa các nhiệm vụ.
- Kết quả benchmark trước và sau.
- Những quyết định kiến trúc quan trọng.

## 5. Ưu tiên P0: Hoàn thiện simulation scheduling

Tìm toàn bộ nơi gọi và triển khai:

- MotionFields_Update
- MotionFields_Init
- MotionFields_Reset
- Wind_Update
- Environment_Update
- FogVolume_Update
- FogVolume_UpdateMotion
- Atmosphere_Update
- ParticleManager_Update
- GranularSim_Update
- EmitterSystem_Update
- Visual Composer update
- MotionFrame update
- Motion GPU scene upload

Đặc biệt kiểm tra:

- main.c
- visual_composer.c/.h
- emitter_system và các file triển khai liên quan
- skill_manager.c/.h
- particle_manager.c
- particle_system.c
- game_screen.c
- sandbox_core.c
- Các scheduler hoặc simulation orchestrator khác.

Xác định chính xác module sở hữu việc advance Motion Field.

Đảm bảo:

- Motion Field không bị update hai lần trong cùng simulation tick.
- Các receiver sử dụng field ở đúng thời điểm simulation.
- CPU và GPU nhận snapshot nhất quán.
- Time offset của substep chính xác.
- Thin pressure wave không bị bỏ lỡ.
- Không tích phân lặp lại cùng một impulse.
- Field lifetime, attack, fade và expiry chính xác.
- Pause, slow motion, hitstop và deterministic capture hoạt động đúng.
- Chuyển map không giữ lại field, fog hoặc obstacle snapshot thuộc map cũ.
- Không có dependency vòng giữa các module.

Không bổ sung lời gọi update một cách mù quáng.

Nếu cần, tái cấu trúc thành simulation phases có ownership rõ ràng, nhưng ưu tiên thay đổi nhỏ nhất đủ để giải quyết vấn đề.

## 6. Ưu tiên P1: Hoàn thiện render pipeline và temporal rendering

Kiểm tra các module:

- taa.c/.h
- taa.fs
- scene_targets.c/.h
- camera_context.h
- post_fx.c/.h
- depth_copy.fs
- depth_copy_camera.fs
- soft_particle.glsl
- bg_luma.fs
- exposure.fs
- volumetric_fog.c
- Các shader và consumer liên quan.

### TAA

Rà soát và tối ưu:

- History rejection.
- Neighborhood clipping.
- Variance clipping.
- YCoCg color space.
- HDR emissive rejection.
- Ghosting.
- Camera jitter.
- Reprojection.
- Camera cut.
- Disocclusion.
- History validity.
- Adaptive resolution.
- HDR/LDR compatibility.
- Memory allocation và reclamation.

Không được để các hiệu ứng kiếm khí, trail, shockwave, lửa hoặc particle phát sáng tạo ghost trail ngoài ý muốn.

Nếu engine chưa có motion vector đầy đủ, không được giả định rằng camera reprojection có thể xử lý chính xác vật thể chuyển động.

Giữ spatial AA fallback khi temporal history không đáng tin cậy.

### Camera và Depth

Đảm bảo thống nhất:

- Perspective và orthographic.
- Near/far plane.
- Actual view/projection matrices.
- Inverse view-projection.
- TAA jitter.
- Render target dimensions.
- OpenGL/Vulkan clip-space conventions.
- Texture Y orientation.
- Linear depth và raw depth.
- Previous-frame và current-frame depth.

Kiểm tra feedback loop, resource hazard, framebuffer transitions và synchronization trên Vulkan.

### Performance

Tìm và loại bỏ:

- Render pass thừa.
- Framebuffer rebinding dư thừa.
- Batch flush dư thừa.
- Clear không cần thiết.
- Texture copy không cần thiết.
- Depth attachment không được sử dụng.
- Shader uniform lookup lặp lại.
- GPU synchronization không cần thiết.
- Full-resolution processing có thể thực hiện ở low-resolution.

Không đánh đổi correctness để giảm một vài lời gọi API.

## 7. Ưu tiên P2: Nâng cấp Volumetric Fog cho VFX võ học

Đây là mục tiêu visual quan trọng tiếp theo.

### 7.1. Volumetric Density Carving

Triển khai khả năng trường lực tạo vùng rỗng trong sương, khói, bụi và linh khí.

Ứng dụng:

- Chưởng lực xé màn sương.
- Kiếm khí mở đường xuyên khói.
- Shockwave đẩy sương ra ngoài.
- Hộ thể tạo vùng không khí sạch.
- Lốc xoáy tạo mắt bão.
- Nhân vật di chuyển nhanh tạo hành lang trong sương.

Yêu cầu:

- Hỗ trợ sphere, capsule, box, directional wave, path tube hoặc những primitive phù hợp.
- Soft boundary.
- Attack/fade envelope.
- Density recovery.
- Có khả năng tạo lớp mật độ tập trung tại rìa vùng bị đẩy nếu phù hợp.
- Không tạo density âm hoặc NaN.
- Hạn chế việc nhân nhiều density multiplier dẫn đến biến mất toàn bộ sương ngoài ý muốn.
- Tương thích Height Fog và Volumetric Fog.
- Có thể tương tác với Motion Field bằng handle hoặc descriptor ổn định.

Ưu tiên giải pháp nhẹ:

- Compact density modifiers.
- Per-volume hoặc per-ray candidate culling.
- Analytical intersection.
- Bounded modifier count.
- Spatial bounds.
- CPU-side preprocessing.

Không gọi toàn bộ Motion Field evaluator cho mỗi raymarch sample của mỗi fragment.

### 7.2. Procedural Density Advection

Nâng cấp từ bulk advection hiện tại sang chuyển động mật độ bên trong fog volume.

Hỗ trợ:

- Curl-driven density distortion.
- Multi-scale turbulence.
- Vortex advection.
- Toroidal circulation.
- Thermal plume deformation.
- Shear flow.
- Directional wake.
- Coherent temporal evolution.

Mục tiêu là tạo:

- Khói cuộn thành từng lớp.
- Chân khí tụ thành xoáy.
- Sương bị kéo theo kiếm.
- Bụi địa chấn cuộn lên.
- Hỏa khí bốc lên theo đối lưu.
- Linh khí chảy dọc đường cong.
- Dòng năng lượng có cấu trúc lớn và chi tiết nhỏ.

Tránh noise đơn thuần thay đổi ngẫu nhiên theo thời gian làm hiệu ứng nhấp nháy.

Đánh giá những phương pháp sau và chọn giải pháp phù hợp với engine:

- Analytical flow mapping.
- Inverse domain warping.
- Multi-phase flow maps.
- Advected procedural noise.
- Sparse local density grids.
- Low-resolution local advection textures.

Không mặc định phải xây dựng một bộ giải fluid simulation 3D hoàn chỉnh.

Giữ giải pháp procedural hoặc analytical cho phần lớn hiệu ứng. Chỉ triển khai volumetric grid simulation nếu benchmark chứng minh có lợi ích visual đủ lớn.

### 7.3. Emissive Volumetric Media

Bổ sung khả năng fog volume có radiance nội tại.

Ứng dụng:

- Linh khí phát sáng.
- Hỏa khí và khói lửa.
- Ma khí.
- Băng khí.
- Pháp trận.
- Kiếm khí.
- Thần long bằng năng lượng.
- Khói phát sáng từ bên trong.

Tách rõ:

- Extinction.
- Scattering.
- Absorption.
- Emission.
- Density.
- Phase function.

Đảm bảo tích phân Beer–Lambert và premultiplied compositing nhất quán.

Không biến emission thành phép cộng màu tùy tiện gây cháy sáng toàn màn hình.

Giữ radiance HDR lớn hơn 1 đến bloom và tone mapping.

Hỗ trợ điều khiển emission theo:

- Vị trí.
- Lifetime.
- Radial profile.
- Density.
- Procedural noise.
- Nhiệt độ hoặc artistic color ramp.
- Skill parameter.

Các fog volume cũ không bật emission phải tiếp tục hoạt động như trước.

### 7.4. Temporal Volumetric Reconstruction

Nghiên cứu và triển khai khi render graph đã đủ ổn định.

Mục tiêu:

- Giảm số bước raymarch.
- Giảm banding.
- Làm God-rays mượt.
- Giữ các cấu trúc sương mỏng.
- Hạn chế flickering.
- Không tạo ghosting đáng kể.

Xem xét:

- Blue-noise jitter.
- Temporal accumulation.
- Camera reprojection.
- Depth rejection.
- Neighborhood clamping.
- Transmittance-aware history rejection.
- Dynamic density rejection.
- History reset khi xuất hiện shockwave hoặc carving mạnh.
- Camera cuts.
- Adaptive quality.
- Half-resolution và quarter-resolution.

Không triển khai thêm history texture nếu lợi ích không đủ bù bandwidth và VRAM.

Phải benchmark temporal reconstruction so với việc tăng trực tiếp raymarch step count.

## 8. Ưu tiên P3: Nâng cấp Cloud, Sky và Atmospheric Scattering

Kiểm tra:

- cloud_sea.fs
- cloud_sea.vs
- map_sky.glsl
- map_props_cloud.inl
- map_props_boundary_contour.inl
- Environment cloud shaders.
- Sky dome shaders.
- Lighting và fog profile.

### Cloud Sea

Nâng cấp chất lượng biển mây dưới các đảo, vách núi và địa hình tiên hiệp:

- Multi-scale cloud morphology.
- Coherent wind advection.
- Domain warping.
- Soft billow structure.
- Horizon blending.
- Silver lining.
- Powder scattering approximation.
- Moonlight.
- Layered cloud depth.
- Terrain intersection fading.
- Screen-space detail LOD.

Ưu tiên nâng chất lượng mà không tăng quá nhiều texture sampling.

Kiểm tra derivative operations trong divergent control flow, đặc biệt đối với Mali Vulkan.

### Atmospheric Scattering

Đánh giá khả năng triển khai:

- Rayleigh scattering.
- Mie scattering.
- Ozone absorption approximation.
- Sun disk.
- Moonlight.
- Aerial perspective.
- Sunset/sunrise colors.
- Sky irradiance approximation.
- Transmittance LUT.
- Multi-scattering LUT nếu phù hợp.

Không nhất thiết phải áp dụng toàn bộ một hệ atmospheric scattering AAA phức tạp.

Chọn phương pháp có tỷ lệ visual/performance tốt nhất cho kiến trúc hiện tại.

Đảm bảo màu sky, fog, cloud, sunlight và ambient lighting nhất quán với nhau.

## 9. Ưu tiên P4: Môi trường phản ứng với võ học

Mục tiêu là tạo cảm giác mỗi kỹ năng thực sự tác động vào thế giới.

Kết nối hệ thống Motion với:

- Fog.
- Smoke.
- Dust.
- Sand.
- Gravel.
- Leaves.
- Grass.
- Trees.
- Cloth.
- Water surface.
- Ribbons.
- Trails.
- Ambient motes.
- Granular materials.
- Environmental particles.

Ví dụ:

### Giáng Long Thập Bát Chưởng

- Directional Pressure Wave.
- Toroidal vortex ring.
- Density carving.
- Wake turbulence.
- Bụi đá bị cuốn theo chưởng lực.
- Cỏ và lá phản ứng với luồng khí.

### Địa Chấn

- Terrain-following Pressure Wave.
- Ground displacement.
- Granular entrainment.
- Bụi cuộn sát mặt đất.
- Obstacle occlusion.
- Density accumulation tại mép sóng.

### Kiếm khí

- Thin directional impulse.
- Path-based flow.
- Historical wake.
- Hành lang rỗng trong sương.
- Ribbon deformation.
- Secondary turbulence.

### Hỏa hệ

- Thermal plume.
- Buoyant smoke.
- Entrainment.
- Emissive media.
- Multi-scale turbulence.
- Tro than và bụi bị cuốn lên.

### Băng hệ

- Cold mist.
- Slow coherent flow.
- Dense ground fog.
- Crystal particles.
- Frost accumulation nếu phù hợp.
- Light scattering có sắc lạnh.

### Tiên khí và pháp trận

- Toroidal circulation.
- Spiral flow.
- Multi-scale curl.
- Emissive density.
- Coherent path transport.
- Layered energy ribbons.

Không hardcode tất cả kỹ năng này vào Environment hoặc Motion System.

Hãy xây dựng reusable primitives và authoring API để các skill có thể tự kết hợp.

## 10. Nguyên tắc tối ưu hiệu năng

### CPU

- Không cấp phát heap trong hot path nếu có thể tránh.
- Dùng fixed-capacity pool khi phù hợp.
- Dùng active list, bitset, sparse iteration.
- Giảm số lượng truy vấn trường lực.
- Broadphase trước narrowphase.
- Cache những phép tính bất biến.
- Tránh lặp lại vector normalization, matrix inversion, sqrt, exp, sin, cos không cần thiết.
- Ưu tiên data locality.
- Cân nhắc SoA nếu benchmark cho thấy có lợi.
- Có fast path khi không tồn tại trường lực hoặc gió đồng đều.
- Giới hạn simulation catch-up sau frame stall.
- Không làm giảm tính ổn định số chỉ để tăng tốc.

### GPU

- Giảm overdraw.
- Giảm texture bandwidth.
- Giảm render pass.
- Giảm số lượng framebuffer transition.
- Giảm SSBO access không cần thiết.
- Tối ưu occupancy và register pressure.
- Tránh vòng lặp có giới hạn quá lớn.
- Giảm divergence ở hot path.
- Early-out có cơ sở.
- Empty-space skipping.
- Quality-dependent sample count.
- Tái sử dụng intermediate results.
- Không bổ sung compute dispatch nếu có thể tích hợp an toàn vào pass hiện có.

Đặc biệt chú ý tile-based GPU và Mali.

### Bộ nhớ

- Không tăng GPU ABI hoặc struct stride nếu không cần thiết.
- Kiểm tra alignment std430/std140.
- Kiểm tra padding giữa CPU và GLSL.
- Tái sử dụng vùng dữ liệu chưa sử dụng khi hợp lý.
- Lazy allocation.
- Transactional allocation.
- Fallback khi cấp phát thất bại.
- Không reload shader khi chỉ resize texture.
- Kiểm tra resource leak, double free và use-after-free.

## 11. Nguyên tắc về toán học và vật lý

Mọi thay đổi phải được rà soát về:

- Đơn vị đo.
- Hệ tọa độ.
- Vector và matrix conventions.
- Numerical stability.
- Floating-point precision.
- NaN/Inf propagation.
- Divide by zero.
- Integer overflow.
- Float-to-int overflow.
- Degenerate geometry.
- Zero-length vector.
- Negative radius hoặc lifetime.
- Boundary discontinuity.
- Integration stability.
- Timestep dependency.

Ưu tiên:

- Analytical solutions khi có thể.
- Stable numerical integration.
- Exponential relaxation.
- Swept intersection.
- Conservative bounds.
- Energy-aware compositing.
- Divergence-free flow khi phù hợp.
- Smooth temporal và spatial envelopes.

Phân biệt rõ giữa mô hình vật lý chính xác và xấp xỉ điều khiển nghệ thuật.

Không tuyên bố một trường lực là physically accurate nếu chỉ là heuristic phục vụ visual.

## 12. Tương thích và giới hạn kiến trúc

Engine phải tiếp tục hỗ trợ những backend và platform hiện có trong repository.

Không:

- Thay engine.
- Chuyển sang Unreal, Unity hoặc Godot.
- Viết lại toàn bộ module chỉ vì thích kiến trúc khác.
- Bổ sung thư viện nặng không cần thiết.
- Thay đổi public API hoặc ABI tùy tiện.
- Phá vỡ skill đang hoạt động.
- Hardcode dependency vòng.
- Đưa renderer-specific logic vào simulation core không cần thiết.
- Thay đổi visual cũ ngoài phạm vi cần thiết mà không ghi rõ.
- Giả định OpenGL và Vulkan có cùng mọi resource/state convention.

Các tính năng visual mới nên opt-in theo từng hiệu ứng khi có chi phí đáng kể.

Cấu hình cũ phải có default tương thích.

Nếu cần thay đổi ABI hoặc data format, phải có kế hoạch migration rõ ràng và sửa tất cả consumer liên quan.

## 13. Quality Scaling

Tích hợp hợp lý với Graphics Quality System hiện có.

Mục tiêu:

- Low: phương pháp analytical, ít texture sample, ưu tiên ổn định.
- Medium: visual tốt với chi phí hợp lý.
- High: hiệu ứng đa tầng và volumetric đầy đủ hơn.
- Ultra: tăng chi tiết cho những hiệu ứng quan trọng.

Không chỉ tăng particle count hoặc raymarch steps để gọi đó là nâng cấp visual.

Ưu tiên lựa chọn thuật toán phù hợp từng quality tier.

Khi hạ quality:

- Không làm gameplay thay đổi.
- Không làm trường lực tác động khác lên gameplay receiver.
- Không gây mất toàn bộ skill visual.
- Không tạo discontinuity mạnh khi chuyển tier.
- Không reload hàng loạt tài nguyên mỗi frame.

## 14. Kiểm thử và benchmark bắt buộc

Trước khi tối ưu, tạo baseline nếu có thể.

Sử dụng build system, autotest và visual capture có sẵn.

### Correctness testing

- Unit test.
- Regression test.
- Randomized testing.
- Edge-case testing.
- Sanitizer.
- GCC/Clang warnings.
- CPU/GPU parity.
- Shader compile/link.
- SSBO layout assertions.
- Resource lifecycle testing.
- Resize và allocation failure.
- Map switching.
- Camera switching.
- Pause và slow motion.

### Performance testing

Đo các chỉ số phù hợp:

- CPU frame time.
- GPU frame time.
- P50/P95/P99 frame time.
- Draw calls.
- Compute dispatch count.
- Render pass count.
- Texture sample count.
- Memory usage.
- VRAM usage.
- SSBO uploads.
- Buffer updates.
- Allocation count.
- Map initialization time.
- Simulation throughput.

Kiểm thử nhiều mật độ đối tượng và nhiều quality tier.

Không chỉ benchmark trường hợp có lợi cho thuật toán mới.

Nếu phương pháp mới chậm hơn trong một số workload, xem xét adaptive fast path hoặc giữ thuật toán cũ cho workload đó.

### Visual testing

Dùng deterministic capture để so sánh trước và sau.

Kiểm tra:

- Perspective.
- Orthographic.
- Camera motion.
- TAA jitter.
- Ban ngày và ban đêm.
- Nền sáng và nền tối.
- Ninh Thuận.
- Map núi cao.
- Các map có sương, mây, đá và vegetation.
- Hiệu ứng hỏa, thủy, phong, thổ và kiếm khí.

Tạo các fixture VFX nhỏ để cô lập từng kỹ thuật nếu test harness hiện tại hỗ trợ.

Lưu screenshot, video hoặc báo cáo visual khi có khả năng.

Không tuyên bố FPS tăng nếu chỉ giảm số lượng phép tính trên lý thuyết.

Không tuyên bố Vulkan/Mali đã pass nếu chỉ kiểm thử trên Mesa OpenGL hoặc mock backend.

## 15. Quy trình làm việc tự động

Thực hiện theo vòng lặp:

1. Đọc source và tài liệu.
2. Xác định vấn đề.
3. Tạo hoặc chạy baseline test.
4. Chọn giải pháp.
5. Triển khai.
6. Build.
7. Chạy test.
8. Benchmark.
9. Kiểm tra visual.
10. Sửa regression.
11. Cập nhật tài liệu tiến độ.
12. Chuyển sang nhiệm vụ tiếp theo.

Không dừng lại sau khi chỉ lập kế hoạch.

Không yêu cầu người dùng cung cấp từng file nếu file đó đã có trong repository.

Chủ động tìm dependency, đọc implementation và sửa consumer liên quan.

Ưu tiên hoàn thành từng nhóm thay đổi nhất quán, có thể build và kiểm thử độc lập.

Nếu gặp blocker:

- Ghi rõ nguyên nhân.
- Tìm giải pháp thay thế.
- Hoàn thành những nhiệm vụ không phụ thuộc blocker.
- Không tạo implementation giả chỉ để báo cáo đã hoàn thành.

Không tự động thực hiện thao tác git phá hủy dữ liệu, xóa asset của người dùng hoặc reset các thay đổi chưa commit.

## 16. Báo cáo sau mỗi giai đoạn

Cập nhật `docs/ENVIRONMENT_MOTION_UPGRADE.md` với:

- File đã chỉnh sửa.
- Vấn đề đã giải quyết.
- Thuật toán mới.
- Thay đổi public API.
- Thay đổi memory layout.
- Tác động đến CPU/GPU.
- Benchmark trước và sau.
- Test đã chạy.
- Test chưa chạy được.
- Hình ảnh kiểm chứng nếu có.
- Regression hoặc hạn chế còn tồn tại.
- Công việc tiếp theo.

Duy trì checklist trạng thái:

- TODO
- IN PROGRESS
- IMPLEMENTED
- TESTED
- BENCHMARKED
- BLOCKED

Phân biệt rõ IMPLEMENTED với TESTED.

Không đánh dấu hoàn thành nếu chưa thực sự triển khai.

## 17. Tiêu chí hoàn thành

Công việc chỉ được coi là hoàn thành khi:

- Kiến trúc simulation và rendering nhất quán.
- Các lỗi nghiêm trọng đã được sửa.
- Những bottleneck có thể xác nhận đã được xử lý.
- Engine build thành công trên các cấu hình có sẵn để kiểm thử.
- Regression tests đạt.
- Không có resource leak hoặc undefined behavior đã biết do thay đổi mới.
- Các tính năng visual mới có reusable API.
- Có quality scaling hợp lý.
- Có tài liệu tích hợp.
- Có bằng chứng kiểm thử và benchmark.
- Những giới hạn chưa thể xác minh được ghi rõ.

## 18. Bắt đầu ngay

Hãy bắt đầu bằng việc kiểm tra repository hiện tại, đặc biệt là:

- visual_composer.c/.h
- Emitter System
- Motion Field scheduler
- taa.fs
- map_sky.glsl
- main.c
- Scene Targets
- Volumetric Fog
- Các CPU/GPU Motion Field evaluator.

Xác minh những nâng cấp trước đây đã được tích hợp đầy đủ và sửa các regression nếu phát hiện.

Sau đó thực hiện lần lượt P0 đến P4.

Được phép thay đổi thứ tự các nhiệm vụ nhỏ nếu dependency hoặc benchmark cho thấy phương án khác hiệu quả hơn.

Hãy chủ động làm việc như một kỹ sư chịu trách nhiệm trực tiếp về chất lượng của engine, không phải một trợ lý chỉ đưa ra lời khuyên.