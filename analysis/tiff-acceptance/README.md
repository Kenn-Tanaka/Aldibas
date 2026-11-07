# V02a：TIFFの独立した全画素受け入れ

2026-11-06。V01の自動受け入れ・自然写真の予備評価に続き、V02のTIFF保存精度を検証する試験を追加した。製品0.1・設定v4・保存方式を維持し、製品コードや配布EXEを変更していない。[ロードマップ](../../ROADMAP_DIBAS64.md#v02a-tiff)・[要件](../../REQUIREMENTS_DIBAS64.md)・[仕様](../../SPEC_DIBAS64.md)に対応する。

## 改善した検証範囲

従来の`tiff_roundtrip`はTIFFタグをPillowで確認し、TIFF→PNGの画素照合には製品のWIC復号を使っていた。16bitの全画素を、製品とは別の復号で直接検証する点が不足していた。一般のPillow RGB復号は16bit成分を8bitへ落とすため、それだけでは下位ビットの保存を判定できない。

[追加試験](../../src/tests/tiff_acceptance.py)は製品の`image_tests`から本番の保存経路を使い、8／16bit×RGB／RGBA×ICC有無×非圧縮／LZW／ZIPの24ファイルを生成する。自作257×129のRGBには低位ビットも変わる高エントロピーな値を用い、Aは0／1／中間の境界前後／最大値を含む。入力PNGは手動チャンク生成で作り、sRGB ICC有無と11811×5906 pixels-per-meterを指定する。

[試験専用の復号](../../src/tests/tiff_pixels.py)はIFD情報のみPillowから取得し、ファイル内のストリップを直接読む。非圧縮はそのまま、ZIPはPython標準zlib、LZWは独立した短い辞書復号処理を使う。MSB順・9～12bit・TIFFの早期コード幅遷移を扱い、クリアコードと終了コードを検査する。画素はIFDのバイト順で整数へ展開し、PNG参照のbig-endian RGB(A)へ揃えて全サンプルを比較する。製品のWIC復号や表示画像を期待値に使わない。

TIFF LZWの早期遷移の確認資料は[libtiffの実装上の説明](https://raw.githubusercontent.com/libsdl-org/libtiff/master/libtiff/tif_lzw.c)。Cコードを製品へ導入せず、試験用のPython復号を独立に作成した。8bitではPillow/libtiffによる全画素復号も追加照合する。16bitは整数サンプルを直接比較するため、完全透明の隠れたRGBや下位8bitも検証対象になる。

対象は製品が現在出力するClassic TIFF・ストリップ・連続RGB・非乗算A・FillOrder=1・Predictor=1。一般のTIFFビューアーや任意ファイル用デコーダーではなく、対象外の配置は明示的に失敗する。今回、水平差分Predictor=2、タイル、平面分離、BigTIFFや圧縮形式全般の対応を追加したものではない。

## 確認内容と結果

- 全24条件で8／16bitのRGB(A)サンプルが完全一致。A=0のRGBも一致した。
- 圧縮タグ、BitsPerSample、サンプル数、非乗算A、RGB配置を照合した。
- ICCは存在時にバイト一致、不在時には追加されていないことを確認した。
- 単位付きのdpiは入力PNGの実値約299.9994×150.0124に対し0.001dpi以内で一致した。
- 1ファイル9／12／19／26ストリップを通過し、端の短い最終ストリップも照合した。
- LZWの9／10／11／12bitを全て通過した。高エントロピー素材ではLZWの方が非圧縮より大きくなる例があるが、サイズ減少を正否ゲートにはしていない。
- 製品自身のTIFF再読込み→PNG往復も併用し、入力PNGが変更されないことと一時ファイルの解放を確認した。

[24条件の結果](results.json)を保存した。Release全ターゲットのビルドと関連5試験が合格した（9.46秒、[実行ログ](regression.log)）。製品側の不具合は今回の確認では見つかっていない。通常回帰・性能試験の全件再実行は行わず、今回のTIFFとPNG精度・密度・履歴の関連試験を実行した。

## 残件と配布への影響

V02全体の完了ではない。TIFF複数ページ原本の別名保存・共通ファイル選択とキャンセル、BMP・GIF／PNG-8の条件を揃えた総合受け入れ、透過グラデーションと3種ディザリングの比較を残す。実資源枯渇・実入力・高DPIはV05／V06と合わせて確認する。

既存ADR-0009のWIC中心のI/O、ADR-0010の原本・保存先保護、ADR-0024のdpi保持方針を適用した。方式や依存の変更がないため、新規ADRは追加しない。Python／Pillowは試験用だけで、製品に独立TIFFコーデックを同梱しない。配布EXE2本とビルド出力の一致・FileVersion／ProductVersion=0.1は[バイナリ記録](binaries.json)で確認する。

```powershell
cmake --build $buildDir --config Release -- /m:1 /nr:false /v:quiet
ctest --test-dir $buildDir -C Release -R '^(tiff_acceptance|tiff_roundtrip|resolution_metadata|png_roundtrip|image_history)$' --output-on-failure
python src/tests/tiff_acceptance.py "$buildDir/Release/image_tests.exe"
```

Python／Pillow、Windows標準のsRGB ICC、書込み可能なTEMPが必要。入力・出力は試験専用TEMPに置き、終了時に解放する。
