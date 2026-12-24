# LethalSlowMo — Changelog dan Riwayat Pengembangan

Dokumen ini mencatat perubahan dari source project awal yang diberikan, penyesuaian environment Visual Studio 2026, pengembangan prediksi projectile, integrasi SKSE Menu Framework, sampai jalur deteksi magic impact v0.3.1.

> **Status validasi:** perbaikan source untuk error MSVC `C7595` telah diterapkan dan paket ZIP diperiksa. Build penuh tetap harus dijalankan pada Windows milik pengguna. Keberhasilan kompilasi sebelumnya hanya membuktikan bagian build yang tidak lagi error; runtime hook magic-impact belum dianggap tervalidasi sampai diuji di Skyrim.

---

# 0.3.2 — Perbaikan crash dan menu SKSE Menu Framework

## Crash saat Greatblade Phalanx (dan hit lain)

- **Penyebab:** hook `Actor::HandleHealthDamage` di 0.3.0/0.3.1 memakai slot vtable `0x106` pada AE. Di CommonLibSSE-NG, `0x106` adalah indeks **VR**; SE **dan** AE memakai `0x104`. Akibatnya plugin menimpa fungsi lain dengan signature berbeda, lalu memperlakukan pointer sembarang sebagai `Actor*`. Kedua crash log berhenti di `LethalSlowMo.dll+0x290DC` (pemanggilan `GetActorCause` pada pointer tersebut).
- Selain itu, nilai damage dari `HandleHealthDamage` bertanda negatif, sehingga jalur lama (`a_damage <= 0` → keluar) tidak pernah bisa memicu slow motion.

## Perubahan jalur magic impact

- Dihapus: hook `MagicTarget::AddTarget`, `ValueModifierEffect::Update`, `Actor::HandleHealthDamage`, beserta pemindaian vtable per detik dan map pointer yang diakses tanpa lock.
- Diganti: hook `ModifyActorValue` (slot `0x20`) pada tujuh vtable turunan `ValueModifierEffect`, dipasang sekali saat DataLoaded.
- Korban hanya dicatat di hook. Slow motion dimulai pada frame berikutnya, dari main thread, **hanya jika target benar-benar mati**. `fMagicSafetyMargin` dan `fMagicDamageMultiplier` sekarang hanya berlaku untuk prediksi projectile.
- Tidak memicu: concentration, constant effect, tick efek berdurasi setelah 0,25 detik (DOT), spell dari cloak, dan enchantment ledakan projectile tipe Lobber (rune).
- `projectileScans` sekarang dilindungi mutex.

## SKSE Menu Framework

- **Penyebab menu tidak muncul:** DLL 0.3.1 dikompilasi tanpa kode UI karena `SKYRIM_MODS_FOLDER` / `IMGUI_LIB_FOLDER` tidak diset.
- `src/MenuAPI.h` baru mengambil fungsi framework saat runtime. UI selalu ikut dikompilasi dan bekerja dengan SKSE Menu Framework versi biasa. SDK, ImGui, dan environment variable tidak diperlukan lagi.

## Status

Belum dikompilasi dengan MSVC dan belum diuji di game.

---

## Ringkasan versi

| Tahap | Fokus | Status |
|---|---|---|
| Source awal / 0.1.0 | Melee, arrow, missile, beam prediction dan global slow motion | Source dasar yang diberikan pengguna |
| VS2026 port | Generator, toolset, CMake, dan kompatibilitas macro Windows | Diterapkan dalam paket perbaikan build |
| Cinematic overhaul v1 | TDM desired-target, actor-cause ownership, homing fallback, ETA-aware slow motion, UI settings | Diimplementasikan; diuji sebagian oleh pengguna |
| Cinematic overhaul v2 | Perbaikan lifetime scan, candidate filtering, projectile impact / ricochet tracking, dan batas durasi | Source diperbarui; kemudian menjadi basis v3 |
| v0.3.0 magic-impact | MagicTarget, ValueModifierEffect, dan Actor health-damage interception | Implementasi diagnostik; perlu pengujian runtime |
| **v0.3.1** | Perbaikan compile-time format error MSVC 14.51 | **Perbaikan source disertakan dalam paket ini; build Windows perlu dikonfirmasi** |

---

# 1. Source awal — sistem inti LethalSlowMo

## 1.1 Tujuan dan alur dasar

LethalSlowMo adalah plugin native SKSE yang berusaha memprediksi apakah serangan pemain berpotensi membunuh target sebelum damage aktual mengenai target. Apabila prediksi lolos pemeriksaan, plugin mengubah global time multiplier untuk menghasilkan slow motion sinematik.

Sistem awal membagi serangan ke tiga jalur:

- **Melee:** dideteksi dari animation graph event milik player.
- **Ranged:** dideteksi melalui update `ArrowProjectile`.
- **Magic projectile:** dideteksi melalui update `MissileProjectile`, dengan `BeamProjectile` sebagai jalur eksperimental yang dapat diaktifkan.

Mod sejak awal berusaha hanya menerima target yang layak dibunuh: aktor hidup, bukan player, bukan essential, bukan ghost, bukan teammate, bukan target killmove, dan—jika `Only Hostile` aktif—hostile terhadap player.

## 1.2 Melee detection

Source awal memasang animation event sink pada player dan memantau tag:

- `preHitFrame`
- `weaponSwing`
- `weaponLeftSwing`

Event tidak langsung melakukan pemindaian berat. Event hanya mengeset flag `meleePending`; pekerjaan prediksi dilakukan pada hook player update berikutnya.

Prediksi melee menjalankan pemeriksaan secara berurutan:

1. Pastikan fitur melee aktif dan slow motion dapat dimulai.
2. Abaikan situasi killmove.
3. Baca `attackData` dari high process player.
4. Ambil attacking inventory entry dan weapon object.
5. Abaikan bow, crossbow, serta staff agar tidak salah diklasifikasikan sebagai melee.
6. Hitung melee reach dari nilai dasar, weapon reach, player scale, dan multiplier konfigurasi.
7. Hitung arah serangan dari facing player dan `attackAngle` animasi.
8. Hitung strike cone dari `strikeAngle` animasi, dengan fallback sudut default.
9. Cari aktor melalui `ProcessLists::highActorHandles`.
10. Filter kandidat, blocking state, perbedaan tinggi, jarak horizontal, strike cone, dan line of sight.
11. Hitung damage menggunakan `RE::HitData::Create`, sehingga engine menyediakan estimasi damage serangan berdasarkan weapon/attack context.
12. Jika hit yang diprediksi adalah critical acak, source awal memilih untuk tidak memicu slow motion karena hasil critical tersebut tidak bisa dipastikan secara konservatif.
13. Jika damage lolos safety margin, mulai slow motion.

Reach dan safety margin disediakan sebagai pengaturan agar prediksi dapat dituning tanpa mengubah algoritma geometri.

## 1.3 Arrow prediction

Source awal memasang hook pada `ArrowProjectile::UpdateImpl`.

Untuk arrow, sistem:

- Membaca shooter dari projectile runtime data dan hanya menerima projectile yang shooter-nya player.
- Membaca posisi dan linear velocity projectile.
- Mengestimasi kemungkinan kontak dengan aktor di sepanjang lintasan.
- Memperhitungkan velocity target untuk memperkirakan posisi target pada waktu kontak.
- Memeriksa ukuran tubuh target sebagai radius/toleransi tabrakan.
- Menggunakan line-of-sight / ray check pada fallback lintasan.
- Mengestimasi damage dari launch damage, armor multiplier target, dan difficulty multiplier player.
- Mengabaikan bonus sneak, critical acak, enchantment, poison, dan mod-specific damage yang tidak tersedia pada titik prediksi tersebut.

## 1.4 Magic projectile prediction awal

Source awal memasang hook pada `MissileProjectile::UpdateImpl` dan `BeamProjectile::UpdateImpl`.

Untuk missile, source memerlukan `data.spell` agar damage spell dapat dihitung. Estimasi spell awal mencakup:

- Detrimental effect yang primary ActorValue-nya Health.
- Archetype `ValueModifier` dan `DualValueModifier`.
- Pemeriksaan kondisi base effect dan effect item terhadap target/caster.
- Spell magnitude entry point.
- Resistensi magic target.
- Difficulty multiplier.

Source awal sengaja mengecualikan concentration casting dan effect dengan duration positif dari prediksi launch-time, karena keduanya tidak dapat diperlakukan sebagai satu impact langsung yang sederhana. Keterbatasan ini kemudian menjadi salah satu alasan penambahan magic-impact path v0.3.

## 1.5 Global slow motion

Source awal memakai global time multiplier melalui `RE::BSTimer`.

Perilaku utama:

- `Time Multiplier` menentukan kecepatan global selama slow motion.
- `Chance` menentukan probabilitas aktivasi saat syarat lethal terpenuhi.
- `Max Wait` membatasi waktu nyata untuk menunggu impact / kematian target.
- Jika target mati atau tidak lagi tersedia, sistem memasuki tail period.
- `Cooldown` mencegah slow motion berikutnya dimulai terlalu cepat.
- Saat selesai, plugin hanya mengembalikan multiplier ke normal jika global multiplier masih sama dengan nilai yang dipasang oleh plugin. Tujuannya mengurangi risiko menimpa perubahan time multiplier milik plugin lain.
- Jam status/cooldown menggunakan `std::chrono::steady_clock`, sehingga timer plugin tidak ikut melambat bersama game.

## 1.6 INI awal

Source awal menggunakan `Data/SKSE/Plugins/LethalSlowMo.ini` dengan kelompok `[General]`, `[SlowMotion]`, dan `[Prediction]`.

Konfigurasi awal meliputi enable flags per kategori serangan, hostile-only, debug logging, global time multiplier, max wait, tail, cooldown, chance, safety margin, projectile lead time, melee reach multiplier, dan opsi penggunaan difficulty multiplier pada melee.

---

# 2. Port build Visual Studio 2026

Tahap ini dilakukan karena project awal memakai preset Visual Studio 2022, sementara environment pengguna adalah Visual Studio 2026.

## 2.1 CMake generator dan toolset

Perubahan konfigurasi:

- Generator `Visual Studio 17 2022` diganti menjadi `Visual Studio 18 2026`.
- Nama configure preset berubah menjadi `vs2026`.
- Platform architecture ditetapkan `x64`.
- Platform toolset ditetapkan `v145`, sesuai MSVC yang terdeteksi pada instalasi Visual Studio 2026 pengguna.
- Minimum CMake dinaikkan ke `4.2`, karena generator VS2026 memerlukan dukungan CMake yang sesuai.
- Build preset Release diarahkan ke configure preset `vs2026`.
- Target tetap menggunakan C++23.

## 2.2 Konfigurasi CommonLibSSE-NG

Project dikonfigurasi untuk satu build yang mengaktifkan Skyrim SE dan AE serta menonaktifkan Skyrim VR:

- `ENABLE_SKYRIM_SE=ON`
- `ENABLE_SKYRIM_AE=ON`
- `ENABLE_SKYRIM_VR=OFF`

CommonLibSSE-NG ditambahkan sebagai subdirectory eksternal dan plugin dibuat melalui helper `add_commonlibsse_plugin`.

Karena VR dimatikan, OpenVR bukan dependency fitur plugin untuk target SE/AE ini. Proses clone submodule Git yang macet bukan bagian dari kompilasi source plugin dan tidak diselesaikan dengan `git add .`.

## 2.3 Windows macro compatibility

Dua benturan macro Windows ditangani:

- `NOMINMAX` ditambahkan sebagai compile definition agar Windows SDK tidak mendefinisikan macro `min` dan `max` yang merusak pemanggilan `std::min` / `std::max`.
- `PCH.h` juga mendefinisikan `NOMINMAX` sebelum header lain dan melakukan `#undef GetObject` bila macro tersebut terdefinisi, agar pemanggilan member CommonLib `GetObject()` tidak diubah oleh alias Windows `GetObjectA` / `GetObjectW`.

Perbaikan ini mengatasi kelompok error sebelumnya:

- `C2589` pada pemanggilan standard-library min/max.
- `C2039` yang menyatakan `GetObjectA` bukan member `RE::InventoryEntryData`.
- Error lanjutan `C3536`, `C2059`, dan `C2737` yang berasal dari ekspresi parsing yang sudah rusak.

---

# 3. Cinematic projectile overhaul v1

Tahap ini menargetkan kelemahan prediksi awal yang terlambat atau tidak terpicu pada arrow dan magic missile, terutama ketika TDM menggunakan predictive aim atau homing.

## 3.1 Engine desired-target tracking

Plugin mulai membaca `ProjectileRuntimeData::desiredTarget` jika tersedia.

Manfaat:

- Target lock engine dapat dipakai sebelum projectile mendekati target.
- ETA dihitung dari jarak projectile-ke-target dibagi kecepatan projectile.
- Jika target valid dan ETA masih di bawah batas konfigurasi, prediksi damage dilakukan terhadap target tersebut.
- Jalur ini tidak mensyaratkan lintasan lurus tetap berpotongan dengan target, karena projectile homing dapat membelok.

Ini adalah integrasi tingkat data engine; plugin tidak memasang hook khusus pada internal TDM.

## 3.2 ActorCause ownership

Ownership projectile tidak lagi hanya bergantung pada `runtimeData.shooter`.

Jika immediate shooter adalah proxy actor, plugin juga dapat memeriksa `ActorCause::actor` untuk melihat apakah player merupakan pihak yang bertanggung jawab.

Tujuan:

- Membuka peluang dukungan automatic / secondary projectile.
- Tetap membatasi trigger pada projectile yang dapat diatribusikan kepada player.
- Tidak menganggap projectile NPC/follower sebagai projectile player hanya karena targetnya hostile.

Jika sebuah mod menghilangkan `shooter`, `ActorCause`, dan informasi ownership lain, plugin belum mempunyai bukti aman untuk mengatribusikannya kepada player.

## 3.3 Kinematic fallback dan actor velocity

Jika tidak ada `desiredTarget`, prediksi kontak lintasan projectile tetap tersedia.

Perbaikan mencakup:

- Actor velocity dipakai untuk memimpin posisi target ke depan.
- Candidate filtering diterapkan selama pemilihan target, bukan hanya setelah target terpilih.
- Blocking actor tidak diperlakukan sebagai target lethal yang sah.
- Fallback trajectory horizon dapat diperpanjang melalui konfigurasi.
- Radius prediksi hitbox dapat dituning.
- Line of sight dapat diwajibkan untuk prediksi lintasan lurus.

## 3.4 Homing-cone fallback untuk magic missile

Untuk magic missile yang dimiliki player tetapi tidak mengisi `desiredTarget`, sistem dapat mencari kandidat hostile dalam cone di depan arah projectile.

Cara kerja:

1. Hitung arah ternormalisasi dari velocity projectile.
2. Hitung jarak dan estimasi ETA kandidat.
3. Lead posisi kandidat menggunakan actor velocity.
4. Ukur keselarasan arah kandidat terhadap arah projectile.
5. Tolak kandidat di luar acquisition angle.
6. Pilih kandidat dengan skor arah terbaik, dengan ETA sebagai tie-breaker.

Jalur ini hanya heuristik. Ia bukan simulasi steering algorithm mod lain dan bisa salah memilih target jika beberapa aktor berada di arah yang mirip.

## 3.5 Scan throttling dan cleanup

Pemindaian kandidat tidak lagi dilakukan tanpa pembatasan pada setiap update projectile.

- Tiap projectile memiliki scan timestamp.
- Interval scan dapat diatur.
- Record projectile yang tidak aktif dibersihkan secara periodik.
- Cleanup dilakukan pada interval terpisah agar tidak menjadi pekerjaan berat setiap frame.

Tujuannya membatasi biaya CPU ketika beberapa projectile berada di dunia bersamaan.

## 3.6 Damage, safety margin, dan ETA

Prediksi projectile memperoleh tuning terpisah dari melee:

- Ranged safety margin.
- Magic safety margin.
- Ranged damage multiplier.
- Magic damage multiplier.
- Homing maximum ETA.
- Homing fallback angle.
- ETA padding.
- Maximum projectile slow-motion duration.

Melee safety margin tetap terpisah sehingga tuning ranged/magic tidak perlu mengubah melee yang sebelumnya sudah cukup baik.

## 3.7 Projectile impact dan ricochet awareness

Sebelumnya, setiap impact projectile dapat dianggap sebagai akhir lintasan. Perilaku tersebut terlalu cepat menghentikan tracking apabila projectile membentur scenery atau aktor lain, termasuk sistem ricochet.

Perubahan:

- Baca `ImpactData::collidee` dari projectile.
- Cocokkan collider yang terkena dengan actor target yang sedang dilacak.
- Impact pada target yang diprediksi dapat memulai impact grace.
- Impact pada scenery / actor lain tidak otomatis mengakhiri slow motion yang sudah aktif.
- Projectile yang sudah impact sebelum sempat memulai prediksi tidak boleh memicu slow motion terlambat.
- Impact grace di-latch satu kali dan tidak diperpanjang setiap frame hanya karena impact record masih ada.

Ini lebih ramah terhadap Ricochet, tetapi bukan simulasi lengkap seluruh aturan pantulan dari mod tersebut.

## 3.8 Slow motion berbasis projectile ETA

Untuk prediksi launch-time yang mempunyai ETA:

- ETA game-time dikonversi menjadi perkiraan waktu nyata dengan memperhitungkan global time multiplier.
- ETA dapat diberi padding untuk lintasan homing dan pergerakan target.
- Wait memiliki batas minimum dan maksimum khusus projectile.
- Projectile jauh tidak dapat menahan slow motion tanpa batas.
- Jika target mati, tail period berjalan.
- Jika target terkena tetapi tidak mati, impact grace menutup sequence.
- Jika tidak ada impact hingga timeout, sequence dihentikan.

---

# 4. SKSE Menu Framework dan settings overhaul

## 4.1 UI opsional

Project menambahkan `src/UI.cpp` dan `src/UI.h`.

Jika SDK SKSE Menu Framework dan ImGui tersedia saat configure, CMake:

- Mencari ImGui Release package.
- Menautkan `ImGui::imgui`.
- Mengimpor library/runtime SKSE Menu Framework.
- Memasukkan include directory dari folder DEV.
- Mendefinisikan `LETHALSLOWMO_HAS_MENU_FRAMEWORK=1`.

Environment variable yang dipakai:

- `SKYRIM_MODS_FOLDER`
- `IMGUI_LIB_FOLDER`

Jika tidak tersedia, UI tidak dikompilasi, tetapi plugin masih menggunakan INI. Kehadiran runtime framework di MO2 saja tidak otomatis menyediakan SDK compile-time.

## 4.2 Halaman pengaturan

Halaman `LethalSlowMo` mencakup:

**Attack categories**
- Melee attacks.
- Arrows / bolts.
- Magic missiles.
- Beam projectiles (experimental).
- Only hostile targets.

**Slow motion**
- Global time multiplier.
- Minimum wait / timeout baseline.
- Maximum projectile slow-mo.
- Tail after kill.
- Cooldown.
- Trigger chance.

**Lethal prediction**
- Melee safety margin.
- Ranged safety margin.
- Magic safety margin.
- Ranged damage estimate multiplier.
- Magic damage estimate multiplier.
- Melee reach multiplier.

**Projectile tracking**
- Engine desired target.
- ActorCause ownership.
- Homing-cone fallback.
- Homing acquisition angle.
- LOS for linear fallback.
- Fallback trajectory horizon.
- Homing maximum ETA.
- ETA padding.
- Projectile scan interval.
- Hitbox prediction radius.
- Impact grace period.
- Debug logging.

Perubahan kontrol berlaku pada settings aktif dan dapat disimpan melalui tombol `Save settings`.

## 4.3 INI load/save

`Settings.cpp` diperluas untuk:

- Membaca seluruh key dari INI.
- Mengabaikan komentar `;` dan `#`.
- Memangkas whitespace.
- Menangani nilai tidak valid melalui warning.
- Meng-clamp nilai numerik ke rentang yang aman.
- Menulis kembali semua opsi melalui `Settings::Save()`.
- Membuat folder `Data/SKSE/Plugins` jika belum tersedia.

Default yang disertakan di INI v3 mempertahankan melee aktif, ranged/magic aktif, beam eksperimental nonaktif, hostile-only aktif, global multiplier 0.30, chance 1.0, tail 0.80 detik, cooldown 4 detik, serta nilai homing/ETA yang lebih permisif dibanding source awal.

---

# 5. Magic impact overhaul v0.3.0

Ini adalah pengembangan utama untuk menangani magic yang tidak diwujudkan sebagai arrow/missile projectile standar.

Masalah yang ingin ditangani:

- Automatic deployment seperti Greatblade Phalanx.
- Summoned moving hazards seperti Flame Tornado.
- Repeated discrete hits yang terjadi selama entity berada di dekat target.
- Secondary / auto-cast magic seperti Lightning Spheres.
- Magic effect yang memanggil damage berkali-kali, tetapi setiap damage merupakan impact/pulse nyata, bukan DOT periodik berbasis durasi biasa.

## 5.1 MagicTarget::AddTarget

Sebuah vtable hook ditambahkan pada `RE::MagicTarget::AddTarget`.

Tujuan hook:

- Mengamati boundary saat magic effect diaplikasikan ke target.
- Membaca caster, target, magic item/spell, effect, source, magnitude, dan duration yang tersedia.
- Menilai apakah caster dapat diatribusikan kepada player.
- Menentukan apakah effect adalah direct detrimental Health effect.
- Menyediakan konteks sementara untuk jalur health-damage yang terjadi secara sinkron saat aplikasi effect.

Hook tetap meneruskan pemanggilan original. Jika target tidak memenuhi syarat, effect tetap diproses oleh engine.

## 5.2 ValueModifierEffect::Update

Sebuah hook global dipasang pada vtable `RE::ValueModifierEffect` untuk memantau update active effect.

Tujuan:

- Mendeteksi active ValueModifier Health effect.
- Mengamati target, caster, spell, effect, source, magnitude, casting type, dan duration.
- Memasang konteks sementara ketika fungsi original dijalankan.
- Menangkap direct health damage yang muncul di dalam update tersebut.

Klasifikasi yang digunakan saat ini adalah heuristik:

- Effect dengan positive duration dan spell bertipe concentration dianggap sebagai continuous concentration tick dan ditekan dari jalur lethal-impact.
- Positive-duration fire-and-forget pulse tidak otomatis ditolak hanya karena duration-nya positif.
- Non-concentration pulse dapat tetap diperiksa sebagai discrete hit.

Klasifikasi ini belum dapat memahami semua custom effect semantics. Mod yang memakai archetype atau jalur damage khusus mungkin memerlukan adapter tersendiri.

## 5.3 Actor::HandleHealthDamage

Sebuah hook pada Actor health-damage handler ditambahkan sebagai fallback paling dekat dengan damage HP yang diterapkan engine.

Perilaku:

- Mengamati target, attacker, dan nilai damage yang dikirim ke fungsi original.
- Jika konteks magic sedang aktif untuk target yang sama, gunakan metadata player ownership dari konteks tersebut.
- Jika tidak ada konteks, coba identifikasi attacker langsung dan ActorCause-nya.
- Membaca Health target sebelum fungsi original menerapkan damage.
- Membandingkan delivered health damage dengan Health dikalikan safety margin.
- Memeriksa target candidate, cooldown/aktivitas slow motion, dan ownership.
- Memulai slow motion jika semua pemeriksaan terpenuhi.
- Meneruskan fungsi original setelah pemeriksaan.

Jalur ini menghindari penghitungan ulang armor/resistance/difficulty pada damage aktual yang sudah dikirim engine, karena hal tersebut bisa menggandakan mitigation.

Catatan: hook ini tidak menjamin semua mod menggunakan fungsi tersebut. Damage yang diterapkan melalui custom ActorValue path, native custom function, atau jalur yang sepenuhnya melewati handler ini belum tentu tertangkap.

## 5.4 MagicDamageContext dan RAII

Implementasi menggunakan `thread_local MagicDamageContext` dan helper `ScopedMagicDamageContext`.

Konteks menyimpan:

- Active flag.
- Player ownership flag.
- DOT/concentration suppression flag.
- Target actor.
- Spell FormID.
- Effect FormID.
- Source FormID.
- String sumber diagnostik.

RAII menyimpan konteks sebelumnya, memasang konteks baru selama pemanggilan original, kemudian memulihkan konteks lama ketika scope selesai. Ini mencegah metadata satu update mencemari pemanggilan lain pada thread yang sama.

## 5.5 Direct Health effect filtering

Pemeriksaan effect memerlukan:

- Effect dan base effect valid.
- Base effect detrimental.
- Primary ActorValue adalah Health.
- Archetype termasuk `ValueModifier`, `DualValueModifier`, atau `Absorb`.

Absorb ditambahkan karena dapat menghasilkan damage Health langsung pada target.

## 5.6 Player ownership

Magic ownership dapat ditentukan melalui:

- Caster reference yang merupakan player.
- ActorCause actor yang menunjuk kembali kepada player, jika opsi ActorCause ownership aktif.
- Attacker langsung pada Actor health-damage handler.
- ActorCause dari attacker pada jalur fallback.

Ini ditujukan agar projectile/proxy actor yang mempertahankan hubungan sebab-akibat ke player dapat diatribusikan dengan benar. Namun, jika Greatblade atau custom magic tidak menyimpan hubungan tersebut, hook damage saja belum cukup untuk membuktikan bahwa damage berasal dari player.

## 5.7 Hook lifecycle dan original function chaining

Hook pada actor dan MagicTarget vtable dipasang secara bertahap melalui pemindaian actor high-process berkala.

Implementasi menyimpan original function pointer per-vtable dan fallback original pointer. `MagicTarget::AddTarget` diusahakan dipasang setelah DataLoaded agar dapat meneruskan fungsi original yang sebelumnya dipasang plugin lain, termasuk potensi hook NOFF.

`Actor::HandleHealthDamage` memakai slot yang dipilih berdasarkan runtime:

- SE 1.5.97: `0x104`.
- AE 1.6.x: `0x106`.

Slot runtime harus selalu diverifikasi terhadap CommonLibSSE-NG/runtime target yang benar sebelum mempublikasikan build untuk runtime lain.

Saat New Game / load transition, state tracking dan cache diagnostik di-reset. Map original vtable pointer tidak dibersihkan karena patch vtable masih aktif; membersihkan map tersebut dapat menyebabkan instalasi berikutnya menyimpan thunk milik plugin sendiri sebagai original dan memicu rekursi.

## 5.8 Debug logging

Mode debug MagicDamage menambahkan log:

- `[MagicDamage] AddTarget`
- `[MagicDamage] AddTarget non-player`
- `[MagicDamage] ValueModifier update`
- `[MagicDamage] concentration tick suppressed`
- `[MagicDamage] probe`
- `[MagicDamage] lethal hit trigger`
- `[MagicDamage] vtables hooked`

Baris `probe` dirancang untuk memperlihatkan target, attacker, attackerCause, damage, HP, required damage threshold, ownership, konteks, candidate, status CanStart, lethal result, spell, effect, dan sumber damage.

Ini penting untuk membedakan:

1. Damage tidak melewati hook yang dipantau.
2. Damage terdeteksi tetapi ownership tidak dikenali.
3. Ownership dikenali tetapi target tidak valid.
4. Damage tidak melewati safety margin.
5. Slow motion sedang aktif atau cooldown.
6. Slow motion berhasil dimulai.

---

# 6. v0.3.1 — Perbaikan compile-time formatting MSVC

## 6.1 Error yang dilaporkan

Build pengguna berhenti pada:

```text
src/Hooks.cpp(353,34): error C7595
std::basic_format_string::basic_format_string: call to immediate function is not a constant expression
```

Callsite yang bermasalah adalah log `ValueModifierEffect::Update`:

```cpp
"duration={:.3f}"
```

Argumen yang diberikan sebelumnya adalah `effect->effectItem.duration`. Pada layout CommonLib yang dipakai project ini, field tersebut bertipe integer-backed `RE::FormID`, sedangkan precision `.3f` memerlukan argumen floating-point. Pemeriksaan format compile-time MSVC 14.51 menolaknya.

## 6.2 Perbaikan

Sebelum pemanggilan logger, nilai duration sekarang dikonversi secara eksplisit:

```cpp
const float durationSeconds =
    static_cast<float>(effect->effectItem.duration);
```

Logger kemudian menggunakan `durationSeconds` untuk `duration={:.3f}`.

Perubahan ini hanya memperbaiki tipe argumen logging. Ia tidak mengubah kalkulasi damage, klasifikasi DOT, hook order, atau perilaku slow motion.

## 6.3 Versi paket

- CMake project version: `0.3.1`.
- vcpkg manifest version string: `0.3.1`.
- Startup log: `LethalSlowMo v0.3.1 magic-impact build loaded`.

---

# 7. Ringkasan konfigurasi v0.3.1

Nilai default dalam INI yang dibundel:

| Key | Default | Arti |
|---|---:|---|
| `bEnableMelee` | `1` | Aktifkan deteksi melee |
| `bEnableRanged` | `1` | Aktifkan arrow / bolt |
| `bEnableMagic` | `1` | Aktifkan magic |
| `bEnableBeam` | `0` | Beam eksperimental; default nonaktif |
| `bOnlyHostile` | `1` | Hanya target hostile |
| `bDebugLog` | `1` | Debug logging aktif |
| `bDifficultyOnMelee` | `1` | Difficulty multiplier pada melee |
| `fTimeMultiplier` | `0.30` | Global game time saat slow motion |
| `fMaxWaitSeconds` | `1.50` | Batas dasar waktu menunggu |
| `fMaxProjectileSlowMoSeconds` | `8.00` | Batas slow motion khusus projectile |
| `fTailSeconds` | `0.80` | Tail setelah target mati |
| `fCooldownSeconds` | `4.00` | Cooldown antar-trigger |
| `fChance` | `1.00` | Probabilitas trigger |
| `fSafetyMargin` | `1.00` | Melee lethal margin |
| `fRangedSafetyMargin` | `0.95` | Ranged lethal margin |
| `fMagicSafetyMargin` | `0.90` | Magic lethal margin |
| `fProjectileLeadTime` | `2.50` | Horizon lintasan fallback |
| `fHomingMaxETA` | `6.00` | Batas ETA target handle / homing |
| `fHomingFallbackAngleDegrees` | `55.00` | Sudut akuisisi fallback |
| `fProjectileETAPadding` | `1.25` | Padding ETA |
| `fProjectileScanInterval` | `0.035` | Interval scan projectile, detik nyata |
| `fProjectileImpactGraceSeconds` | `0.30` | Grace setelah impact target |
| `fProjectileHitRadiusMult` | `1.15` | Multiplier radius hit prediction |
| `fRangedDamageMultiplier` | `1.00` | Kalibrasi damage ranged |
| `fMagicDamageMultiplier` | `1.00` | Kalibrasi damage magic |
| `fMeleeReachMult` | `1.10` | Multiplier reach melee |
| `bUseDesiredTarget` | `1` | Gunakan target handle engine |
| `bUseActorCauseOwnership` | `1` | Gunakan ActorCause untuk ownership |
| `bUseHomingFallback` | `1` | Aktifkan homing-cone fallback |
| `bRequireProjectileLOS` | `1` | LOS untuk fallback lintasan lurus |

Nilai tersebut adalah default paket. User dapat memiliki INI lokal berbeda yang harus dipertahankan saat update.

---

# 8. Compatibility design dan batasan yang diketahui

## 8.1 Mod yang dipertimbangkan dari modlist pengguna

Modlist yang dipakai saat analisis memuat, antara lain:

- True Directional Movement dan TDM Target Fix.
- Precision dan Precision Creatures.
- Ricochet — Arrow Physics Framework.
- NOFF — No Offensive Friendly Fire.
- Phalanx & Soulmass Magic.
- Radiant Bow.
- BFCO / BFCO NG.
- Combat Pathing Revolution.
- Sekiro Combat S.
- Time Control dan Slow Time Edit.

## 8.2 Prinsip kompatibilitas

Plugin tidak mengedit:

- ESP/ESL records.
- Weapon records.
- Magic records.
- Projectile records.
- Animation behavior files.

Interaksi dilakukan melalui SKSE/CommonLib hooks dan pembacaan runtime data. Ini mengurangi konflik record-level, tetapi **tidak menjamin kompatibilitas universal**. Dua plugin yang menimpa vtable slot atau fungsi engine yang sama masih harus saling chain.

## 8.3 Keterbatasan TDM dan custom homing

`desiredTarget` adalah jalur early prediction yang paling kuat jika mod aim system mengisinya. Homing-cone fallback hanya heuristik berdasarkan arah/velocity dan kandidat actor. Ia tidak membaca steering internals seluruh mod.

## 8.4 Keterbatasan custom magic entities

Magic impact hooks memperluas jangkauan deteksi, tetapi tidak menjamin semua custom magic.

Jika sebuah mod:

- Tidak mengisi caster/shooter/ActorCause.
- Menggunakan non-actor proxy yang tidak memiliki ownership reference.
- Mengubah Health melalui jalur yang melewati `Actor::HandleHealthDamage`.
- Menggunakan custom archetype yang bukan direct detrimental Health effect yang dikenali.
- Mengaplikasikan damage secara native/scripted tanpa `MagicTarget::AddTarget` atau `ValueModifierEffect::Update`.

Maka LethalSlowMo mungkin masih tidak melihat event yang cukup untuk mengatribusikan damage ke player.

## 8.5 DOT versus repeated collision pulse

Klasifikasi saat ini membedakan sustained concentration Update dari discrete fire-and-forget pulse menggunakan casting type, duration, dan konteks hook. Ini bukan bukti semantik sempurna. Beberapa mod dapat memakai effect duration untuk lifetime entity tetapi damage-nya berasal dari collision pulse; sebaliknya, mod lain dapat meniru pola damage pulse dengan implementasi yang berbeda.

## 8.6 Global time multiplier

LethalSlowMo tetap mengubah global time multiplier. Mod seperti Time Control dan Slow Time Edit juga dapat memengaruhi sistem waktu global. Plugin mencoba tidak memaksa multiplier menjadi 1.0 jika nilai global sudah berubah di luar nilai yang dipasang plugin, tetapi interaksi aktual harus diuji dalam game.

---

# 9. Checklist validasi runtime berikutnya

Setelah v0.3.1 berhasil dibuild dan dipasang, pengujian yang disarankan:

1. Melee lethal untuk memastikan jalur lama tidak mengalami regresi.
2. Arrow biasa ke target yang cukup lemah.
3. TDM homing arrow dengan target lock.
4. Magic missile biasa.
5. TDM homing magic missile.
6. Greatblade Phalanx dengan damage test tinggi.
7. Greatblade Phalanx dengan damage normal.
8. Fire Storm / Flame Tornado untuk repeated collision pulse.
9. Lightning Spheres untuk auto-targeted repeated projectile pulse.
10. Non-player caster / enemy magic untuk memastikan tidak memicu player slow motion.
11. Concentration spell yang jelas merupakan continuous damage untuk memastikan tidak menghasilkan trigger berulang yang keliru.
12. Save/load atau New Game untuk memastikan lifecycle hook tidak memasang thunk rekursif.
13. Time Control / Slow Time Edit aktif untuk memeriksa konflik global multiplier.

## 9.1 Interpretasi log Greatblade / custom magic

- Tidak ada `[MagicDamage] probe` saat HP musuh turun: damage route kemungkinan melewati hook yang sekarang dipantau.
- Ada `probe`, `playerOwned=false`: ownership chain belum teridentifikasi.
- Ada `probe`, `playerOwned=true`, `candidate=false`: target ditolak filter target.
- Ada `probe`, `lethal=false`: delivered damage belum melewati safety margin.
- Ada `probe`, `canStart=false`: slow motion sedang aktif, cooldown, atau global time multiplier sedang diubah plugin lain.
- Ada `lethal=true` dan `canStart=true` tetapi tidak ada `lethal hit trigger`: perlu audit jalur `SlowMo::Start`.
- Ada `[MagicDamage] lethal hit trigger`: fallback damage-hit berhasil memulai slow motion.

---

# 10. Status akhir paket v0.3.1

**Yang sudah dilakukan pada source:**

- Port konfigurasi build dari VS2022 ke VS2026.
- Perbaikan Windows macro compatibility.
- Mempertahankan sistem prediksi melee.
- Menambahkan early target-handle prediction untuk projectile.
- Menambahkan ActorCause ownership.
- Menambahkan homing-cone fallback magic missile.
- Menambahkan scan throttling dan cleanup.
- Memperbaiki penanganan impact target dan non-target.
- Menambahkan ETA-aware projectile slow motion dan batas durasi.
- Menambahkan optional SKSE Menu Framework page.
- Memperluas Settings INI load/save.
- Menambahkan MagicTarget / ValueModifier / Actor health-damage interception.
- Menambahkan metadata konteks dan diagnostik MagicDamage.
- Menjaga original vtable function maps saat reset state.
- Memperbaiki format logging duration untuk MSVC 14.51.

**Yang belum dapat diklaim selesai:**

- Build akhir v0.3.1 belum dikonfirmasi melalui MSVC pengguna.
- Hook v0.3 magic-impact belum dibuktikan berhasil menangkap Greatblade Phalanx.
- Fire Storm dan Lightning Spheres belum diuji runtime.
- Compatibility nyata dengan setiap plugin yang memodifikasi hook/vtable sama belum diverifikasi.
- Early slow motion untuk semua custom summoned entity belum dijamin; sebagian jalur fallback baru dapat memicu pada lethal damage pulse aktual.

---

*Changelog disusun dari source project awal dan paket-paket LethalSlowMo yang dibuat selama percakapan pengembangan ini. Bagian runtime yang belum diuji ditandai secara eksplisit sebagai belum tervalidasi.*
