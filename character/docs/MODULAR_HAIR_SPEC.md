# Modular Hair Specification (Hair-Card / AI / Blender / MakeHuman Pipeline)

Quy chuẩn tạo và nạp **kiểu tóc 3D rời** cho Wuxing Skills (`assets/characters/equipment/hair/<id>.glb`), tự động khớp mọi thân người (`male_body.glb`, `female_body.glb`) và mọi khuôn mặt rời (`MODULAR_SLOT_HEAD`) nhờ thuật toán **Universal Runtime Spherical Skull + Ear-Exclusion** trong [`character/modular_character.c`](../modular_character.c).

---

## 1. Kiến trúc engine hỗ trợ sẵn (Tự động tại runtime)

Khi bất kỳ file `.glb` tóc nào được nạp vào `MODULAR_SLOT_HAIR`, engine tự làm 4 việc:
1. **Nhận diện hộp sọ & vành tai tự động (`MeasureBodyHeadBounds`)** trên bất kỳ đầu/mặt nào (`male_body`, `female_body`, hay đầu AI/Blender mới).
2. **Co giãn hộp sọ phi tuyến (`skullR[12][24]`)**: giữ khoảng hở an toàn trên vòm sọ ở mọi góc 360° bất kể hình dáng đầu tròn/dài/hẹp.
3. **Tự động tránh lỗ tai (`Ear-Exclusion` / `Ear-Curtain`)**:
   - Tóc ngắn / búi / buộc / tết → tự lùi viền lá tóc sau vành tai, tuyệt đối không xuyên vào trong hốc tai.
   - Tóc dài xõa che tai → tự vòm nhẹ ra ngoài vành tai, không để đầu tai xuyên qua màn tóc.
4. **Alpha Hair-Card 2 mặt + Nhuộm 6 màu**: shader `surface_lit.fs` bật `u_alphaCutoff = 0.35`, lật pháp tuyến mặt sau (`!gl_FrontFacing`), không đổ bóng khối vuông, và tự động chuẩn hóa nền độ sáng bỏ qua pixel trong suốt (`FaceDetail_GetNeutralHairTexture`) khi nhuộm `Huyền Mặc / Nâu Hạt Dẻ / Nâu Gụ / Hắc Lam / Muối Tiêu / Bạc Sương`.

---

## 2. Hai nguồn tạo tóc mới (Đẹp nhất → Nhanh nhất)

### Nguồn A (Khuyên dùng — Đẹp & nhẹ chuẩn game AAA): Alpha Hair-Card (MakeHuman CC0 / Blender / HairCard-AI)
- Cấu tạo bằng **các dải lá tóc mỏng (hair cards)** có texture **RGBA PNG có kênh Alpha trong suốt** ở chân tóc và đuôi sợi.
- Dung lượng chuẩn: **320–650 KB / kiểu** (`3k–10k tris`, texture `512×512 RGBA`).
- Công cụ nhập MakeHuman CC0: [`tools/import_makehuman_hair.py`](../../tools/import_makehuman_hair.py) (tự thêm mũ chân tóc bên trong, tự drape ngoài lưng/vai áo `ao_so_nhap_nam` & `dpbb`, gắn đủ 28 xương `Spine2/Neck/Head/cloth_hair_*`).

### Nguồn B (AI 3D: Tripo3D / Meshy / Rodin / Hunyuan3D / HairGen)
> **Lưu ý quan trọng khi dùng AI 3D:** AI tạo mesh đặc (solid clay) rất dễ tạo ra "mũ đất sét" dày, viền chân tóc sắc cứng, và nặng `4–15 MB`. Để ảnh AI đưa vào game đẹp và hòa quyện, **BẮT BUỘC** tuân thủ bảng quy định bên dưới rồi chạy qua pipeline chuẩn hóa trước khi cài.

---

## 3. Quy định bắt buộc cho model tóc tạo bằng AI

| Hạng mục | Quy định bắt buộc | Lý do kỹ thuật |
|---|---|---|
| **Chỉ có tóc (Wig-only)** | Chỉ xuất **mái tóc rỗng bên trong**, **KHÔNG** kèm mặt, tai, cổ, vai, da người, hay mũ nón (`non_la` là slot riêng). | Tránh chồng 2 khuôn mặt hoặc cắt rách viền trán khi xóa mặt thủ công. |
| **Chân tóc ôm tự nhiên** | Chân tóc trán phải cong tự nhiên (dáng chữ M nhẹ hoặc ngôi giữa/lệch có lọn mái mỏng rủ che viền trán), **không cắt thẳng ngang như nồi úp**. | Che mối nối giữa lưới tóc và da trán mà không cần độ dày giả. |
| **Vùng tai rõ ràng** | Tóc ngắn/búi phải để chừa hốc tai; tóc dài xõa phải buông **rộng hơn thái dương 1–2 cm**. | Kết hợp thuật toán `Ear-Exclusion` ở runtime cho độ khớp 100%. |
| **Phần tóc dài sau lưng** | Tóc dài dưới gáy phải hơi **uốn ngả ra sau lưng (`-Z`)** chứ không rủ thẳng đứng đâm vào vai/ngực. | Tránh xuyên qua cổ áo và vai áo cổ trang `ao_so_nhap_nam.glb`. |
| **Hướng & tư thế** | Đứng thẳng (`+Y` lên trên), đối xứng theo trục `X = 0`, mặt tóc hướng thẳng ra trước (`+Z`). | Khớp chuẩn trục `male_body.glb` / `female_body.glb`. |
| **Vật liệu & ánh sáng** | Texture **matte (lì nhẹ)**, màu đen mực/than chì trung tính (`lum ~ 0.05–0.25`) hoặc xám trung tính; **KHÔNG** vẽ bóng trắng kiểu nhựa/kim loại hay bóng đổ đen kịt lên texture. | Engine tự chiếu sáng HDR + hỗ trợ nhuộm cả 6 màu tóc; bóng trắng nướng sẵn sẽ làm tóc trông như nhựa. |
| **Phụ kiện (trâm/mão)** | Nếu có trâm ngọc/mão vàng, tách thành **material riêng** (`prim[1+]`), không gộp chung với tóc (`prim[0]`). | Khi người chơi nhuộm tóc Bạc Sương/Nâu, trâm vàng/ngọc vẫn giữ đúng màu. |
| **Định dạng & dung lượng** | Xuất `.glb` (hoặc `.obj` + `.png` RGBA). Sau xử lý tối đa **4k–12k triangles**, texture **512×512 PNG** (tổng file **≤ 650 KB**, tối đa 1.1 MB với tóc dài cực chi tiết). | Tránh nặng bộ nhớ GPU/VRAM và giữ 60 FPS khi đông NPC. |
| **Chuẩn xương & skinning** | 28 xương (`20` Mixamo + `8` `cloth_hair_*`), `JOINTS_0` **bắt buộc `uint8` (`5121`)**, đỉnh đầu 100% `Head`, gáy trộn `Neck`, tóc dài dưới cổ chuyển sang `Spine2` (75%) + `cloth_hair_*` (25%). | `character_model.c` đọc `boneIndices` dạng `unsigned char`; rigging sai sẽ làm nổ đỉnh về `Hips` hoặc tóc đâm vào ngực khi cúi đầu. |

---

## 4. Mẫu Prompt chuẩn cho AI tạo tóc (Copy-Paste)

### Mẹo quan trọng khi dùng AI 2D → 3D (hiệu quả nhất)
1. **Bước 1 (Tạo ảnh 2D tham chiếu sạch trước):** Tạo ảnh **chính diện + góc nghiêng 3/4** trên nền xám trung tính `#808080`, đặt tóc lên **đầu ma-nơ-canh trơn màu xám mờ không có mắt/mũi/miệng** (hoặc tóc rời) — ảnh 2D đẹp giúp Tripo/Meshy/Rodin tạo form chuẩn hơn rất nhiều so với text-to-3D thuần.
2. **Bước 2 (Image-to-3D):** Bật chế độ **Quad / Clean Low-Poly (~8k–12k tris)**, **Matte PBR (Roughness cao)**, tắt metallic, xuất `.glb`.
3. **Hoặc tốt hơn nữa:** Dùng AI tạo **hair cards** (như *HairCard-Gen* / *Blender Hair Tool* / *MakeHuman Community CC0*) để có kênh **Alpha trong suốt** ở chân tóc & đuôi sợi.

### Prompt mẫu 1 — Tóc Kiếm Khách Nam (Búi cao + Mái phượng rẽ ngôi)
```text
Game-ready 3D Eastern Wuxia male hairstyle wig ONLY (no face, no skin, no ears, no neck, no shoulders, no clothes), Where Winds Meet style. Hollow wig shell designed to fit a realistic male human head: natural feathered hairline with wispy center-parted bangs framing temples, swept-back hair gathered into a compact high topknot bun on the crown with a sleek dark-gold hairpin, layered tapered back hair flowing slightly backward over the upper back. Thin layered hair strands with natural flow (NOT thick clay tubes, NOT helmet-like). Matte ink-black hair strand texture with subtle fine fibers, even diffuse unshadowed studio lighting (no white specular glare, no baked shadows), upright front-facing symmetric pose on plain #808080 gray background, clean topology 6k-12k triangles.
```

### Prompt mẫu 2 — Tóc Nữ Hiệp Cổ Trang (Búi nửa cài trâm ngọc + Xõa dài)
```text
Game-ready 3D Eastern Wuxia female hairstyle wig ONLY (no face, no skin, no ears, no neck, no shoulders, no clothes), Where Winds Meet aesthetic. Hollow wig shell for a realistic East Asian female head: soft airy forehead wisps with gentle center part, delicate cheek-framing side strands, elegant half-up looped bun on upper crown pinned with a slim jade hairpin, long silky layered back hair sloping gently backward to clear the shoulders and upper back. Fine separated hair locks with tapered tips (NOT blocky clay, NOT solid plastic). Matte dark charcoal-black strand texture, flat even studio lighting with zero harsh highlights, upright front-facing pose on solid #808080 gray background, 8k-12k triangles.
```

### Prompt mẫu 3 — Tóc Thôn Dân / Tráng Sĩ Nam (Ngắn tự nhiên, chân tóc mềm)
```text
Game-ready 3D East Asian male short textured hairstyle wig ONLY (no face, no skin, no ears, no neck, no clothes). Hollow wig cap for a realistic male head: natural layered short-to-medium hair with soft wispy forehead bangs, clean sideburns tapering neatly in front of the ear cutout, clean tapered nape hairline. Detailed layered hair strands (NOT helmet blob). Matte natural dark ink-black hair texture, flat neutral unlit lighting without shiny glare, front-facing upright pose on #808080 gray background, 4k-8k triangles.
```

### Prompt mẫu 4 — Tóc Bô Lão / Tiên Ông (Búi tròn cổ điển, trán cao uy nghi)
```text
Game-ready 3D Eastern Wuxia elder male swept-back topknot hairstyle wig ONLY (no face, no skin, no beard, no ears, no neck, no clothes). Hollow wig shell for a realistic mature male head: dignified slightly high natural hairline, neatly combed-back fine hair strands gathered into a traditional round crown bun secured with a simple wooden pin, clean ear clearance and neat nape. Matte neutral dark-charcoal or soft silver-gray strand texture, even flat studio lighting, front-facing pose on #808080 gray background, 5k-9k triangles.
```

### Prompt mẫu 5 — Tóc Thôn Nữ / Thiếu Nữ (Tết bím cổ truyền)
```text
Game-ready 3D traditional Vietnamese/East Asian young woman braided hairstyle wig ONLY (no face, no skin, no ears, no neck, no clothes). Hollow wig shell for a realistic female head: gentle side-swept bangs softening the forehead hairline, sleek crown gathered neatly into one thick woven braid (or twin braids) curving gently backward to rest outside the back of a robe. Crisp woven hair strand texture, matte ink-black tone under flat even studio lighting, front-facing pose on #808080 gray background, 6k-10k triangles.
```

### Negative Prompt (luôn dán kèm nếu tool hỗ trợ)
```text
face, head skin, eyes, nose, mouth, ears, neck, shoulders, torso, clothes, hat, helmet, clay blob, thick plastic tubes, glossy chrome shine, white specular highlight, harsh shadows, pedestal, stand, asymmetrical tilt
```

---

## 5. Quy trình đưa file `.glb` mới vào game

1. Nếu là file MakeHuman CC0 (`.mhclo` + `.obj` + `.png` RGBA):
   ```bash
   python3 tools/import_makehuman_hair.py \
     --zip /path/to/pack.zip --asset hair/<ten_toc> \
     --out assets/characters/equipment/hair/<id_moi>.glb --name <Ten>
   ```
2. Nếu là file AI `.glb` rời: gửi đường dẫn file `.glb` cho agent xử lý bằng pipeline chuẩn hóa (tự căn hộp sọ, thêm mũ chân tóc, drape tránh xuyên áo, nén texture 512px, gắn 28 xương `uint8`).
3. Thêm mục mới vào `assets/characters/item_catalog.json` (`slot: "hair"`, `is_skinned: true`) và chạy kiểm chứng:
   ```bash
   ./build/wuxing --verify-hair /tmp/hair_check
   ```
