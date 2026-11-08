# V02a：TIFFの独立した全画素受け入れ

## 複数ページ原本の保存操作（2026-11-08追記）

透過・ICC付き16bitの追加検証: Classic TIFFの非乗算RGBA 2ページにsRGB ICCを付け、アルファ0／1／32767／32768／65535と完全透明の非ゼロRGB、変化する下位ビットを含む先頭ページを生成した。同一パスとハードリンクへの保存拒否、保存先選択・詳細設定のキャンセル、別名保存時の原本・文書・履歴保護を確認した。出力の先頭ページに対して独立したTIFFストリップ復号で16bit RGBAの全サンプルとICCバイト列を照合し、出力が1ページであることを確認した。`save_file_workflow`、`save_conflict`、`tiff_roundtrip`、`tiff_acceptance`の4件が合格（23.59秒、[ログ](multipage16-alpha-icc.log)）。今回の入力は自作・非圧縮であり、実カメラ由来の複数ページ素材や実機操作の受け入れを意味しない。製品コード・設計判断の変更はなく、ADRの追加・変更はない。

16bit複数ページの追加検証: 外部入力としてClassic TIFFの2 IFD・非圧縮RGBAストリップを試験側で生成し、RGBの下位ビットが変化する64×48画像を先頭ページとした。アルファは全画素不透明。実際の画面操作で同一パスとハードリンクへの保存拒否、保存画面・詳細設定のキャンセルと別名保存を確認し、元ファイルのバイト・文書状態・Undo／Redoを保った。別名出力は独立したストリップ復号で16bitの全RGBAサンプルを編集後の期待値と照合し、1ページであることも確認した。Releaseの試験EXEを再ビルドし、`save_file_workflow`、`save_conflict`、`tiff_roundtrip`、`tiff_acceptance`の4件が合格（21.98秒、[ログ](multipage16-regression.log)）。半透明・ICC付きの複数ページ、実カメラ素材や手動操作はこの試験の対象外。製品コードと設計方針の変更はなくADRの追加・変更はない。

同一ファイル保護の再検証: 同一パスとハードリンクを別々の試験プロセスで指定し、Windowsの上書き確認に同意した後、Aldibasの複数ページ原本保護メッセージが表示されることを確認した。警告表示中に原本の全バイト、画素・深度・ICC・dpi・保存先・未保存状態・Undo／Redoと複数ページ保護フラグを照合し、各プロセス終了後にも元ファイルとリンクのバイト列を確認した。先の連続操作で起きた警告後の再入は、各条件を別プロセスに分けて避けている。引き続く別名保存と独立全画素照合も従来どおり確認した。[試験ログ](multipage-identity-isolated.log)、保存競合とTIFF入出力を含む[関連4試験](multipage-identity-regression.log)はすべて合格。8bitの合成TIFFに対する自動検証であり、16bitや実カメラ素材、手動操作は対象外。製品コード・設計判断の変更はなくADRの追加・変更はない。

同一パス調査の続き: 共通保存画面の上書き確認にはID 0の「はい」ボタンが使われ、以前のIDYES検索では操作できなかった（[構造の記録](multipage-controls-diagnostic.log)）。ボタン操作後、Aldibasの複数ページ原本保護メッセージまで到達したが、試験は警告後の操作でタイムアウトし、原本・履歴の事後照合やハードリンクの検証は完了しなかった（[試行](multipage-identity-final.log)）。途中の試験コードを戻し、既存`save_file_workflow`が合格することを再確認した（[ログ](multipage-identity-second-restore.log)）。上書き拒否の全受け入れは引き続き未完了。製品コードとADRの変更はない。

同一パス・ハードリンクの検証着手: 共通保存画面で既存の原本パスを選んだ後、試験が確認画面を処理できずフェーズ8でタイムアウトした（[試行ログ](multipage-identity.log)）。画面の詳細と、製品の同一ファイル拒否へ到達したかは確認できていない。試験側の未完了操作を除去し、従来の保存操作試験の合格を再確認した（[ログ](multipage-identity-restore.log)）。同一パスとハードリンクの受け入れは未完了として維持し、Windows共通ダイアログの上書き確認を操作できる方法を調べる。試験失敗を製品の拒否機能の失敗や成功と断定しない。

追加検証: 通常保存のキャンセル後、「パラメータを変更して保存」で別名を選び、TIFF設定画面でLZWからZIPへ切り替えてキャンセルした。画素・原本バイト列・保存先・未保存状態・Undo／Redo・複数ページ保護・圧縮設定が維持され、出力が作成されないことを確認した。その後の通常保存による別名保存と独立した全画素照合も引き続き合格。[3試験のログ](multipage-settings-cancel.log)、選択操作の戻り値も検査した後の[最終ログ](multipage-settings-final.log)。同一パス・ハードリンクの拒否と実機素材は引き続き未検証。製品コードや設計方針の変更はなくADRの追加・変更はない。

Pillowで生成した異なる2ページの8bit RGBA TIFFを実際のMainFrameで開き、左右反転・上下反転・UndoでUndo／Redoを持つ状態にする。通常保存コマンドで共通保存ダイアログが開くこと、キャンセル後に画素・深度・ICC・dpi・保存先・未保存状態・Undo／Redoと原本バイト列を保つことを確認した。その後、同じコマンドから別名のTIFFを保存し、原本を変更せず保存先が新しいファイルに変わること、複数ページ保護フラグが解除されることを確認した。Pillowで出力を独立に読み、編集後の先頭ページと全画素が一致し、1ページのみであることを確認した。

Release試験EXEを再ビルドし、`save_file_workflow`、`tiff_roundtrip`、`tiff_acceptance`の3件が合格（[ログ](multipage-workflow.log)）。非一様画像の全画素照合を追加した後に`save_file_workflow`を再実行し合格した（[最終ログ](multipage-final.log)）。元と同一パス・ハードリンクを選んだ際の拒否、詳細TIFF設定のキャンセル、16bitや実カメラ由来の複数ページ入力は今回の対象外。V02全体は未完了。製品コード・設計判断は変更しておらず、ADRの追加・変更はない。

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
