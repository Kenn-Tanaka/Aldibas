# U05 印刷解像度の保持と画像情報

2026-11-05。[ADR-0024](../../ADR.md#adr-0024)に従い、画像ごとの任意の横／縦dpiを追加した。表示画面のモニターDPIとは別の値である。

## 検証範囲

- `image_resolution`: 8／16bit×透過有無でPNG・TIFF・JPEG・BMP・WebPの既知dpi／指定なし往復、PNG-8、PNGメモリストリーム、複製・選択コピー、リサイズ、切り抜き、90度回転、3点切り抜きとUndo／Redo、部分補正を挟む履歴を照合。
- 平坦な正方形を直角で切り抜き、画素が同じでも横／縦dpiの交換を履歴へ確定することを確認。
- 境界検査付きExif解析の切断入力・ゼロ分母・相対単位、非有限・ゼロのdpi、DIB／DIBV5のメモリ入力を確認。
- PNGの出力上限を超えるdpiで保存を拒否し、既存ファイルのバイト列と一時ファイル数が変わらないことを確認。
- `resolution_metadata`: Pillowで独立生成した小数dpi、インチ／cm／相対単位、Exif Orientation 1／6／8、JPEGのJFIF、PNGのpHYs欠落・無単位・ゼロ軸を含む39条件。出力メタデータもPillowで確認。
- `image_info`4条件: 本番Ctrl+D、既知dpi表示、未指定表示、画面の読み取り専用とモーダル保護、原本全画素・ICC・dpi・Redo・保存先の保護。

## 実装時に確認した挙動

WICのTIFFエンコーダーは、フレームのメタデータライターへResolutionUnit=1を指定しても、Commit時に絶対単位を補う。SetResolution(0,0)も不正引数で拒否する。そのため、dpi未指定の場合だけ未公開の一時出力のIFDを読み、単位を相対値へ補正してからストリームを確定する。全出力をバッファへコピーしない。独立デコーダーでResolutionUnit=1と再読込み時の指定なしを確認した。

WICのネイティブTIFF／JPEGメタデータクエリーが返す有理数は、この環境ではLowPartが分子、HighPartが分母だった。縦横の異なる小数を外部生成した入力で照合し、解像度の逆数を誤採用しないことを確認した。

## 実行環境と制限

MSVC x64 Release、既存の`Aldibas-build-avif`でビルド。保存試験のTEMP／TMPには書込み可能なビルド内`r06-temp`を指定した。既知の隔離Window Station制約がある`clipboard_formats`と、CPU演算性能の`performance`ラベルは回帰実行から除外する。PNG／DIBのメモリ入出力は試験したが、外部アプリとの交換はV03、AVIFのdpi取得はP01、高DPI実モニターの配置はV06に残る。

全体の実行結果は[回帰ログ](regression.log)とロードマップの最新U05記録を参照する。
