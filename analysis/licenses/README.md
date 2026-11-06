# 依存ライブラリのライセンス調査

実装追記（2026-11-06・L01～L04）: 以下の当初監査で指摘したIJG・AV1特許文・個別著作権の表示を補い、16文書を同梱・EXEへ収録するライセンス画面とテキストコピーを実装した。元の監査JSONと指摘は履歴として残す。現行の結果・未検証範囲は[実装検証記録](../license-viewer/README.md)を参照する。

最新の本体方針（2026-11-06）: ユーザー指定でApache-2.0へ変更した。[LICENSE](../../LICENSE)、[NOTICE](../../NOTICE)、[ADR-0039](../../ADR.md#adr-0039)参照。同梱ドキュメントに加え、画面での全文確認とテキストコピーを[ロードマップL04a～d](../../ROADMAP_DIBAS64.md#license-viewer-plan)へ登録した。以下の依存とEXEの監査は過去のスナップショットであり、L01～L04の実装完了を意味しない。

調査日: 2026-11-06。対象は製品0.1の現在のビルド設定、同梱ソースアーカイブ、上流の許諾文、配布中の`Aldibas.exe`。アプリのプログラム・EXE・依存バージョンは変更していない。

主要な画像ライブラリの著作権ライセンスは、商用利用・改変・静的リンク・ソース非公開の製品配布を認める。今回の組込構成に、Aldibas全体のソース公開を求めるGPL／LGPL依存は確認しなかった。ただし、**現在の表示・同梱文書だけで配布条件をすべて満たしたとは判断できない**。IJGの明示的な利用表示、AV1の特許許諾文、個別ファイルの著作権表示に補足が必要である。

著作権ライセンスと特許許諾は別に扱う。以下は実際の本文と構成の調査結果であり、第三者特許を含む網羅的な非侵害調査ではない。

追記（2026-11-06）: 再配布条件を緩やかにするための0BSD／MIT等の比較を[配布ライセンス候補](DISTRIBUTION_OPTIONS.md)へ記録した。その後、ユーザー指定で本体MITと権利表示`Aldibas Project (Kenichiro Tanaka)`を採用し、[LICENSE](../../LICENSE)・[LICENSING.md](../../LICENSING.md)・[ADR-0038](../../ADR.md#adr-0038)を整備した。以下のEXE監査結果とL01～L04は当時のままで、配布表示の修正は未実装。

## 実行ファイルへ組み込まれる依存

| 依存 | 用途・構成 | ライセンス | 主な配布条件・現況 |
| --- | --- | --- | --- |
| IJG JPEG 9f | JPEGエンコード。`ijg_encoder`へ必要なCソースを静的ビルド | IJG License | バイナリ配布時は添付文書にIJG利用の所定の謝辞が必要。ソース配布時は元READMEを保持し、変更を明記。独立した9fの項目・謝辞が現在の第三者表示にない。下記L01。 |
| libwebp 1.6.0（decode／encode／demux／mux、SharpYUVを含む） | WebP入出力 | BSD-3-Clause＋Googleの追加特許許諾 | 著作権・条件・免責をソース／配布資料で保持。名称を無断で推奨・宣伝に使わない。COPYING／PATENTSはEXE内の301／302にあり、元ファイルと一致。SharpYUVも同じルートCOPYING／PATENTSを参照する。 |
| libavif 1.4.2のコア | AVIFコンテナ解析・変換 | BSD-2-Clause | 著作権・条件・免責を保持。`src/obu.c`はdav1d由来のBSD-2-Clause表示もある。全体LICENSEを303へ格納しているが、個別著作権の補足が必要。下記L03。 |
| dav1d 1.5.4 | AV1復号、8／16bit・x64アセンブリ | BSD-2-Clause | 著作権・条件・免責を保持。COPYINGは304。VideoLANの他製品がGPLであっても、このライブラリをGPLとは扱わない。個別著作権とAV1特許は下記L02／L03。 |
| dav1d内の`src/ext/x86/x86inc.asm` | x64アセンブリ用マクロ | ISC形式の個別許諾 | 著作権・許可・免責文を保持する。x264由来という名称だけでGPLと判断しない。このファイルは独立した許可文を持ち、305に格納済み。 |
| libavif内の`third_party/libyuv` | AVIF_LIBYUV=OFFでも組込みの代替スケーリング5ソースがビルドされる | BSD-3-Clause＋Googleの追加特許許諾 | LICENSE／PATENTS／AUTHORSを306～308に格納済み。外部libyuv全体を使わないことは、内包コードの許諾表示が不要という意味ではない。 |
| Microsoft C++標準ライブラリのヘッダー | C++20のSTLを使用 | Apache-2.0 WITH LLVM-exception | インストール済み`include/vector`等のSPDX表示で確認。コンパイルの結果としてオブジェクトに埋め込まれる部分にはLLVM例外がある。MSVCランタイム全体を同じOSSライセンスとは扱わない。 |
| MSVCランタイム・Windows SDK由来の配布可能コード | Releaseは/MT。Windows標準DLLを呼び出す | Microsoftのソフトウェア使用許諾・再配布条件 | 有効な開発環境の使用許諾と再配布条件に従う。/MTはライセンス条件の免除ではない。所有者のVS Community利用資格の確認は今回の調査対象外。OSのDLLやOSフォントを配布物へコピーしていない。 |

根拠:

- IJG: 同梱`jpegsrc.v9f.tar.gz`の`jpeg-9f/README`、LEGAL ISSUES。[公式9fアーカイブ](https://www.ijg.org/files/jpegsrc.v9f.tar.gz)。**libjpeg-turboのライセンスで代用しない**。
- WebP: 固定版の[公式COPYING](https://github.com/webmproject/libwebp/blob/v1.6.0/COPYING)と[PATENTS](https://github.com/webmproject/libwebp/blob/v1.6.0/PATENTS)、[SharpYUVソース](https://github.com/webmproject/libwebp/blob/v1.6.0/sharpyuv/sharpyuv.c)。
- libavif: 固定版の[公式LICENSE](https://github.com/AOMediaCodec/libavif/blob/v1.4.2/LICENSE)、[obu.c](https://github.com/AOMediaCodec/libavif/blob/v1.4.2/src/obu.c)。LICENSEには未使用のiccjpegやAndroid Gradle等の条文も含まれる。実際に組み込まれるコア・libyuvと、アーカイブ中の未使用ファイルを区別する。
- dav1d: [COPYING](https://github.com/videolan/dav1d/blob/1.5.4/COPYING)、[READMEのライセンス・特許説明](https://github.com/videolan/dav1d/blob/1.5.4/README.md)、[x86inc.asm](https://github.com/videolan/dav1d/blob/1.5.4/src/ext/x86/x86inc.asm)。
- libyuv: 上記libavif LICENSEの`third_party/libyuv/*`節、および既存の[LICENSE](../../src/vendor/LIBYUV-LICENSE.txt)／[PATENTS](../../src/vendor/LIBYUV-PATENTS.txt)。これらは前回取得した固定上流コミットの本文。今回、chromium.googlesource.comの該当URLはWeb閲覧ツールから取得できず、再取得による照合はしていない。
- Microsoft: [STL LICENSEとLLVM例外](https://github.com/microsoft/STL/blob/main/LICENSE.txt)、[VC再配布の説明](https://learn.microsoft.com/en-us/cpp/windows/redistributing-visual-cpp-files?view=msvc-170)、[VS 2022再配布一覧](https://learn.microsoft.com/en-us/visualstudio/releases/2022/redistribution)。STLの参照先は現行上流であり、ローカルのヘッダーでもSPDX識別子を確認した。

## ビルド・試験時だけの依存

| 依存 | 許諾 | AldibasのEXE配布への関係 |
| --- | --- | --- |
| Meson 1.9.2 | Apache-2.0 | ソースアーカイブをリポジトリに同梱し、COPYINGを保持している。EXEには組み込まない。Meson自体を再配布する場合は許諾コピー、変更表示、該当NOTICEの保持等の条件を確認する。 |
| CMake | BSD-3-Clause（内包する第三者コードにはそれぞれの条件） | 開発環境に導入して使う。ツールをEXEと一緒には配布しない。 |
| Ninja | Apache-2.0 | 同上。 |
| NASM | BSD-2-Clause | 同上。組立てたコードの許諾はdav1d／x86inc等の入力ソースに従う。 |
| Python 3.10 | PSF License Version 2と履歴上の許諾・内包依存の条件 | 同上。Python本体の使用だけでAldibasをGPLにする条件はない。 |
| Pillow等の試験環境 | 今回は実行時依存としては扱わない | 色比較・AVIF符号化等の試験にだけ使い、アプリEXEへ組み込まない。試験環境一式を配布する場合はその構成で別途確認する。 |

公式資料: [Meson 1.9.2 COPYING](https://github.com/mesonbuild/meson/blob/1.9.2/COPYING)、[CMake](https://cmake.org/licensing/)、[Ninja 1.12.1 COPYING](https://github.com/ninja-build/ninja/blob/v1.12.1/COPYING)、[NASM](https://www.nasm.us/doc/nasm01.html)、[Python 3.10](https://docs.python.org/3.10/license.html)。開発ツールの一般的な許諾確認であり、インストール環境に含まれる全ての追加パッケージの監査ではない。

## 配布前に補足すべき項目

### L01: IJG JPEG 9fの利用表示

9fのREADMEは、バイナリ配布時の添付文書に次の記載を求める。

> this software is based in part on the work of the Independent JPEG Group

現在の[第三者表示](../../THIRD_PARTY_NOTICES.md)にIJG JPEG 9fの項目がなく、EXE内に9f READMEはない。303のlibavif LICENSEに古いiccjpegの条文と上記文言の引用は含まれるが、実際にリンクするJPEG 9fの利用を明示する謝辞の代わりとして頼らない。ソースアーカイブ内の9f READMEは残っているため、ソース提供側の本文自体が消失したわけではない。

推奨: 第三者表示に独立したIJG 9fの項目と上記謝辞を追加し、9fの著作権・免責・条件を保持したREADMEを配布物から参照できる形で同梱する。

### L02: AV1の特許許諾文

dav1dの`doc/PATENTS`には**Alliance for Open Media Patent License 1.0**がある。ルートのCOPYINGだけを調べると見落とす。READMEも、dav1d自体がAV1特許について特別な権利を与えるものではないとしてこの文書を参照している。

[同梱版の特許許諾文](https://github.com/videolan/dav1d/blob/1.5.4/doc/PATENTS)と[AOM公式本文](https://aomedia.org/license/patent-license/)は、許諾対象者の必要特許請求項の提供、許諾本文の同梱、特許訴訟に関する終了条件等を定める。これらの特許許諾に依拠して配布する場合、バイナリの説明・法的表示等にも本文を含める条件を確認する必要がある。現在のEXEのRCDATAにこの文書はない。ソースアーカイブ内の`doc/PATENTS`には存在する。

推奨: 使っている版の`doc/PATENTS`を全文保持して配布物の法的表示へ追加し、第三者表示から区別して案内する。単に「BSDだから特許も無条件・無料」と記載しない。本文追加だけで、配布者が保有する必要特許の条件や第三者特許の非侵害確認まで完了したとは扱わない。

### L03: 個別ファイルの著作権表示

上流の集約COPYING／LICENSEだけで、実際のソースヘッダーにある表示をすべて網羅できていない。

- libavifの`src/obu.c`とdav1dの`src/win32/thread.c`等には**Two Orioles, LLC**の著作権とBSD-2-Clauseの配布条件がある。現在の8件のEXE内文書には同社名がない。[obu.c](https://github.com/AOMediaCodec/libavif/blob/v1.4.2/src/obu.c)、[Windowsスレッド実装](https://github.com/videolan/dav1d/blob/1.5.4/src/win32/thread.c)。
- dav1dの`src/fg_apply_tmpl.c`には**Niklas Haas**、libavifの`src/properties.c`には**Brad Hards**の著作権がある。これらも実ビルドのソース一覧に含まれる。
- 著作権の年・主体が集約文書と異なるものを含め、[収集結果](inventory.json)にソースごとの表示を記録した。先頭42行の抽出とビルドマニフェストの照合であり、全ヘッダー・生成物・最終リンクで残る全コードの厳密なSBOMではない。

推奨: コンパイル対象とそのヘッダー／アセンブリの個別許諾を照合し、必要な著作権・条件・免責を第三者表示へ補足する。上流のCOPYING本文は書き換えず、追加著作権一覧や個別許諾として分離して保持する。

### L04: 利用者から表示を読む経路

RCDATA 301～308へ文書が入っていることは検証できたが、現在のバージョン情報画面にライセンスを閲覧・保存する操作はない。バイナリ内部に文書があることだけをもって、全許諾の「添付文書・配布資料で提供」という条件を満たすと断定しない。

推奨: 単一EXE配布を継続するなら「第三者ライセンス」画面で本文を読め、テキスト保存もできるようにする。あるいは、必要な全文を収めたライセンス文書を必ずEXEと一緒に配布する。これは推奨案であり、今回UI方式の変更は採用・実装していない。

## 検証と範囲

[検証スクリプト](audit_resources.py)を実行し、EXEをデータとして読み込んで8件のRCDATAを抽出した。301～308は全て`src/vendor`の対応ファイルとバイト単位で一致。ビルドマニフェストから画像依存の216ソースを収集し、個別著作権の手掛かりを記録した。EXEを実行する検証やプログラムの変更は行っていない。

検証対象のSHA-256は`3FDEDBA2097C3A9138EBBF5BA840AF57F24C22A08786C01BA3C13EE15480F624`。[結果JSON](inventory.json)に各RCDATAと元のREADME／PATENTSのサイズ・ハッシュを残した。

- `libheif`・HEICコーデック、AOMエンコーダ、Gradle、libavifのiccjpegアプリ、外部の完全なlibyuvを、現行EXEの組込依存と混同しない。上流アーカイブにあることとアプリにリンクすることを区別した。
- リポジトリ全体の再配布では、ツール用ソース、写真・ICC・テスト素材等の個別条件も保持する必要がある。これら全資産の権利確認、`dibas`内の旧バイナリの再配布許諾、Aldibas本体のライセンス決定はこの依存ライブラリ調査では行っていない。
- 依存の採用・所有権・配布方式は変更しておらず、新規ADRは作成していない。L01～L04は調査で見つかった修正候補であり、修正済みとは記録しない。
