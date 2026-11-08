# sRGB出力変換APIの整理（R16c）

実施日: 2026-11-07

## 変更

画面ICCを使わないsRGB出力の`WicImageIO::displayTile`を`exportTileSrgb`へ改名した。画面向けの`screenTile`／`screenTile16`とは、呼出し名だけで用途を識別できる。共通内部変換は`convertTileToOutputProfile`とし、出力先プロファイルを明示する。全リポジトリ内呼出しと関連仕様を更新した。旧名互換ラッパーは追加していない。

変換計算、入力・出力形式、表示ガンマ、アルファ処理は変更していない。保存・クリップボード・壁紙ではsRGB経路を使い、画面描画ではモニターICCを選ぶ既存境界を保つ。

## 検証

- Releaseの製品と全試験EXEを`aldibas_test_binaries`で再ビルド: 成功。
- 関連回帰10件: すべて合格（CTest 7.34秒）。サンドボックス内の最初の実行では、OSが一時ファイルの確定を拒否して9件が`0x80070005`となったため、許可を得て制限外で同じ10件を再実行し合格を確認した。
  - `high_precision_color`
  - `resolution_metadata`
  - `tiff_roundtrip`
  - `indexed_transparency`
  - `display_correction_color`
  - `png_roundtrip`
  - `bmp_jpeg`
  - `gray_icc`
  - `wallpaper_color`
  - `display_correction`
- 配布EXEは同じRelease成果物へ更新した。ビルド出力と`Aldibas.exe`、`Aldibas-0.1-updated.exe`のSHA-256はすべて`6ABC6D095C47DCACB07D80CD909C06CD114B46A80EDA92B8B0B85EF457E96758`。FileVersion／ProductVersionは0.1。
- `git diff --check`: 成功（CRLF変換に関する警告のみ）。

## 未完了

この変更はAPI名と内部関数名の明確化であり、色処理の品質を新たに証明するものではない。実モニター間のICC表示、実際の外部アプリとのクリップボード交換、V01～V06の出荷受け入れ、R11～R15の残件、R16の演算ターゲット分離評価は継続する。これらが残るためバージョンは0.1を維持する。
