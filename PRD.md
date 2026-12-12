# PRD — LibTool 1.2

**Status:** Draft · **Tanggal:** 12 Desember 2026  
**Platform:** Android · **Runtime sasaran:** Unity/IL2CPP

## Ringkasan

LibTool adalah overlay native Android untuk inspeksi dan debugging runtime Unity/IL2CPP. Pengguna membuka menu mengambang di atas aplikasi target untuk mencari class, melihat method dan field, memanggil method, menginspeksi object, serta menggunakan patch, redirect, dan tracing. UI native menggunakan Dear ImGui; jalur render yang ditemukan menggunakan hook `eglSwapBuffers` dan OpenGL ES 3.

Fokus rilis 1.2 adalah memperjelas kontrol UI, menjaga status operasi runtime tetap akurat, dan mencegah force close saat memuat detail besar. Fitur placeholder harus tetap diberi status yang jujur.

## Analisis kondisi saat ini

| Area | Kondisi dalam source |
|---|---|
| Android/native | Android Gradle + C++20; minimum API 19; NDK 25.2.9519653; ABI `arm64-v8a` dan `armeabi-v7a`. |
| Render | Hook EGL, backend Android ImGui/OpenGL ES 3. Belum ditemukan backend Vulkan aktif. |
| Menu | Floating icon membuka/menyembunyikan menu; Tools dan Settings selalu tersedia. |
| Tab opsional | Tracing, Dumper, Strings, Scripting, AI/MCP dapat diaktifkan dari Settings. AI/MCP kosong. |
| Explorer | Pilihan image, pencarian/filter class/method/field, tabs class, detail method, dan Split Layout daftar/detail. |
| Method | Caller biasa, Call in Main Thread melalui scheduler Unity, Patcher/Restore, Redirect, Tracer/Hooker, C++/hex/assembly view. |
| Inspector | Tabel field/property, nilai, dan tipe; ada refresh dan operasi edit yang didukung. |
| Settings | Bahasa Indonesia/English/Vietnamese, FPS 60–120, preset tema, warna aksen, skala, fullscreen, tab visibility, dan penyimpanan konfigurasi lokal. |
| Lua | Editor, paste, clear, Run, dan log tersedia. Runtime belum dibundel; Run saat ini menyatakan bahwa skrip belum dieksekusi. |
| AI/MCP | Tab placeholder; belum ada koneksi atau aksi MCP. |
| Dokumentasi | README terutama berisi cara memuat library; panduan pengguna dan matriks kompatibilitas belum lengkap. |

### Kesenjangan utama

1. UI operasi berisiko harus mencerminkan keberhasilan runtime, bukan hanya klik tombol. Restore wajib mengembalikan hook/byte dan state UI bersama-sama.
2. Daftar class dan method dapat besar. Split Layout harus memakai panel scroll dengan ukuran terukur dan tidak membuka class berat otomatis saat diaktifkan.
3. Bahasa perlu diterapkan konsisten ke label dan pesan milik aplikasi; API, class, dan nama runtime tetap tidak diterjemahkan.
4. Lua belum dapat dianggap sebagai fitur eksekusi sampai runtime, bridge IL2CPP, timeout, serta penanganan error selesai.
5. Vulkan/JSHook belum terbukti didukung dari jalur source yang ditemukan; perlu perangkat dan jalur build untuk memvalidasinya.

## Tujuan

- Temukan class/method/field IL2CPP dengan pencarian yang cepat dan terarah.
- Inspeksi object dengan tabel yang mudah dibaca dan nilai null yang eksplisit.
- Menjalankan Call, Patch, Redirect, dan Tracing dengan validasi, status, dan pemulihan yang benar.
- Menjaga menu tetap dapat digunakan pada layar ponsel, daftar besar, serta orientasi berbeda.
- Menyimpan preferensi UI lintas sesi.
- Mengembangkan Lua dan AI/MCP tanpa menyatakan fitur siap sebelum implementasinya ada.

## Pengguna sasaran

Pengembang atau peneliti yang memiliki izin untuk menguji aplikasi Unity/IL2CPP pada perangkat Android. Mereka perlu melihat struktur runtime, memeriksa nilai object, dan menjalankan operasi debugging secara terkendali.

## Ruang lingkup

### Rilis dasar

- Overlay, floating icon, tab utama, dan checkbox Settings untuk tab opsional.
- Explorer, pencarian, split layout, detail class/method/field, dan inspector object.
- Caller biasa dan Call in Main Thread.
- Patcher, redirect method yang signature-nya kompatibel, tracer/hooker, serta Restore.
- FPS, bahasa, tema/warna aksen, skala, serta persistensi preferensi.
- Stabilitas OpenGL ES 3 pada ABI yang dikonfigurasi.

### Tahap lanjutan

- Runtime Lua native dengan bridge IL2CPP minimum.
- Investigasi Vulkan/JSHook di perangkat sasaran.
- Spesifikasi terpisah untuk koneksi AI/MCP; tab tetap kosong sampai itu disetujui.

### Di luar rilis dasar

- Klaim kompatibel dengan setiap game, perangkat, versi Unity, atau proteksi aplikasi.
- Koneksi jaringan/credential dari placeholder AI/MCP.
- Klaim bahwa Run Lua mengeksekusi skrip sebelum runtime tersedia.

## Persyaratan fungsional

### P0 — alur inti dan stabilitas

**FR-01 Overlay:** Ketika panel disembunyikan, floating icon tetap tampil dan dapat membuka panel. Overlay tersembunyi tidak boleh memblokir input game.

**FR-02 Tab:** Tools dan Settings selalu tersedia. Checkbox Settings mengatur Tracing, Dumper, Strings, Scripting, dan AI/MCP serta tersimpan lintas restart. AI/MCP adalah satu tab kosong tanpa subtab.

**FR-03 Search:** Pengguna memilih image, mencari class, dan mengganti filter Class/Method/Field. Perubahan hasil tidak boleh menggunakan pointer runtime yang sudah tidak valid.

**FR-04 Split Layout:** Checkbox Split Layout berada tepat di bawah search bar class. Panel kiri memuat daftar, panel kanan memuat detail. Keduanya scrollable dan berukuran aman untuk layar ponsel. Saat diaktifkan, detail tidak dibuka otomatis; pengguna memilih class dahulu. Jika filter menghilangkan class terpilih, panel detail dikosongkan.

**FR-05 Detail:** Pemilihan class membuka method/field dengan ID UI unik, termasuk bila beberapa tab explorer terbuka. Membuka/menutup detail tidak merusak state tab lainnya.

**FR-06 Inspector:** Kolom Field/Property, Value, Type berada pada posisi yang benar. Null ditampilkan eksplisit. Edit hanya tersedia untuk tipe/operasi yang didukung. Error read/write ditampilkan dan tidak menutup aplikasi.

**FR-07 Caller:** Call biasa dan Call in Main Thread menghasilkan output atau pesan error. Pemanggilan main-thread berjalan melalui scheduler thread Unity. Tombol memiliki ukuran sentuh yang nyaman dan seimbang.

**FR-08 Patcher/Redirect:** Patch memvalidasi return type. Redirect menyediakan pemilih class, filter method, dan hanya menerima signature yang cocok. Status ON/OFF sesuai hook yang benar-benar aktif. Restore mengembalikan byte/hook asli dan memperbarui UI hanya setelah operasi berhasil.

**FR-09 Ketahanan UI:** Error operasi runtime tidak menghentikan loop render atau input. Operasi gagal tidak memberi notifikasi sukses.

### P1 — preferensi dan kegunaan

**FR-10 FPS:** Pilihan 60, 70, 80, 90, 100, 110, 120 berlaku pada loop overlay dan diterapkan ke game melalui API Unity bila tersedia. Bila API game gagal/tidak ada, overlay tetap dibatasi dan UI menunjukkan fallback.

**FR-11 Bahasa:** Indonesia, English, dan Tiếng Việt diterapkan ke label, pengaturan, status, serta pesan error produk. Nama API/runtime tidak diterjemahkan.

**FR-12 Tema:** Pengguna dapat memilih preset dan warna aksen lewat color picker. Perubahan langsung terlihat dan tersimpan lintas sesi dengan kontras teks memadai.

**FR-13 Skala/layout:** UI mendukung portrait, landscape, skala berbeda, dan area sentuh yang layak. Panel dan popup tidak melewati batas layar.

**FR-14 Tab alat:** Tracing, Dumper, dan Strings mempertahankan perilaku yang ada. Operasi panjang memberi status/progres dan cara pemulihan jika tersedia.

### P2 — scripting dan backend

**FR-15 Lua:** Bundel runtime Lua, editor, Run, paste, clear, dan log. Bridge minimum: cari class, memperoleh object/transform, baca/tulis field yang didukung, dan panggil method. Error sintaks/runtime dicatat. Batas eksekusi mencegah skrip loop tak terbatas membekukan render.

**FR-16 AI/MCP:** Placeholder tidak membuka jaringan atau meminta credential. Transport, autentikasi, privasi, dan izin aksi memerlukan spesifikasi serta persetujuan terpisah.

**FR-17 Vulkan/JSHook:** OpenGL ES 3 tetap baseline. Vulkan/JSHook dinyatakan didukung hanya sesudah jalur integrasi, build, fallback, dan uji perangkat tersedia.

## Persyaratan nonfungsional

- **Stabil:** kegagalan satu fitur tidak merusak render atau tab lainnya.
- **Responsif:** enumerasi besar tidak memblokir UI tanpa batas; daftar panjang dapat di-scroll.
- **Kompatibel:** dokumentasikan Android API, ABI, NDK, Unity/IL2CPP, dan backend yang benar-benar diuji.
- **Persisten:** konfigurasi memiliki default, validasi rentang, dan fallback untuk data hilang/rusak.
- **Diagnostik:** log mencatat konteks operasi dan error tanpa spam per frame.
- **Maintainable:** pemisahan menu/render, alat, bridge IL2CPP, dan konfigurasi dipertahankan.

## Preferensi dan lifecycle state

Simpan bahasa, FPS, tema, empat komponen warna aksen, skala, tab visibility, serta preferensi layout yang memang dimaksudkan untuk lintas sesi. Alamat runtime, object pointer, status patch, redirect, dan hook tidak boleh dipulihkan dari konfigurasi lama. Saat proses baru dimulai, status runtime dibaca ulang atau diinisialisasi nonaktif.

## Alur pengguna utama

1. Overlay dimulai di aplikasi target yang kompatibel dan memperlihatkan ikon.
2. Pengguna membuka Tools, memilih image, lalu mencari class.
3. Pengguna mengaktifkan split bila perlu, memilih class, dan membuka method/field atau inspector.
4. Pengguna melakukan Call/Call in Main Thread atau operasi patch/redirect yang tersedia.
5. Pengguna memeriksa hasil/status dan melakukan Restore setelah selesai.
6. Pengguna mengatur bahasa, FPS, warna, skala, dan visibilitas tab dari Settings.
7. Pengguna menyembunyikan menu; floating icon tetap tersedia.

## Kriteria penerimaan

- Kedua ABI yang didukung dapat dibangun dalam konfigurasi Android yang disepakati.
- Tab opsional dapat diaktifkan/nonaktifkan dan pengaturan bertahan setelah restart; Tools/Settings tidak bisa disembunyikan.
- AI/MCP kosong dan tidak membuka koneksi; ikon mengambang membuka kembali panel.
- Bahasa, FPS, preset/warna, skala, dan visibilitas tab berlaku serta tersimpan. API FPS game yang tidak tersedia tidak mematikan batas FPS overlay.
- Split checkbox berada di bawah search; pengaktifan tidak force close atau memuat detail otomatis; pemilihan class menampilkan detail.
- Explorer diuji pada hasil kosong/besar, filter berubah, beberapa tab, portrait/landscape, dan skala UI.
- Inspector menempatkan nama/nilai/tipe dengan benar dan menangani null, bool, integer, float, string, enum, object/reference.
- Call dan Call in Main Thread menampilkan hasil/error. Redirect menolak signature inkompatibel. Patch/redirect/hook Restore sesuai keadaan runtime.
- Lua hanya dinyatakan siap setelah skrip berhasil dan error diuji, bridge minimum berfungsi, batas eksekusi berlaku, serta UI tetap merender.
- OpenGL ES 3 diuji pada target ABI. Vulkan/JSHook hanya dicantumkan setelah ada perangkat/jalur build pembukti.

## Strategi pengujian

- Build Debug/Release untuk arm64-v8a dan armeabi-v7a.
- Uji UI manual untuk ukuran layar, orientasi, split, pencarian, tab, skala, tema, warna, bahasa, dan ikon.
- Uji inspector pada nilai null dan tipe umum; uji write yang valid dan gagal.
- Uji call, scheduler main thread, patch, redirect valid/invalid, tracer/hooker, dan restore.
- Restart proses untuk verifikasi preferensi; uji konfigurasi kosong, rusak, dan nilai di luar rentang.
- Stress test class/method banyak, pergantian tab cepat, dan kegagalan operasi.
- Catat model perangkat, Android API, Unity version, ABI, dan backend grafis setiap uji.

## Tahapan rilis

1. **P0 stabilitas:** overlay, explorer/split, inspector, call, patch/redirect/restore, penanganan force close.
2. **P1 pengalaman:** persistensi, lokalisasi, FPS fallback, tema/warna, skala, konsistensi tombol.
3. **P2 Lua:** runtime, bridge minimum, timeout, log, dan uji error.
4. **Eksplorasi:** validasi Vulkan/JSHook dan spesifikasi integrasi AI/MCP terpisah.

## Risiko dan pertanyaan terbuka

- Metadata, stripping, generic method, dan versi IL2CPP berbeda antar target.
- Patch/hook/pemanggilan yang salah dapat merusak proses; alamat/signature perlu divalidasi dan Restore harus dapat diandalkan.
- Main-thread scheduler bergantung pada runtime Unity target.
- Vulkan membutuhkan jalur render selain hook EGL saat ini.
- Tentukan matriks resmi perangkat, versi Android/Unity, dan game yang diuji.
- Tentukan runtime Lua/API yang dipakai dan batas capability bridge.
- Tentukan cakupan istilah JSHook dan kebutuhan AI/MCP berikutnya.

## Referensi source

- `app/src/main/jni/Main.cpp` — tab, settings, preferensi, bahasa, FPS, tema.
- `app/src/main/jni/Menu/ImGui.cpp` — hook EGL, ImGui backend, loop overlay.
- `app/src/main/jni/Tool/Tool.cpp` — tools, tracing, dumper, strings, tabs.
- `app/src/main/jni/Tool/ClassesTab.cpp` / `.h` — explorer, caller, patcher, redirect, split layout, inspector.
- `app/src/main/jni/Tool/Unity.cpp` / `.h` — integrasi Unity dan main-thread scheduler.
- `app/build.gradle`, `app/src/main/jni/CMakeLists.txt` — versi, Android, ABI, dan build native.
- `README.md`, `CHANGELOG.md` — dokumentasi penggunaan dan catatan versi.
