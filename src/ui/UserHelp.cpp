#include "UserHelp.h"
#include "UiFont.h"
#include "app/Resources.h"
#include <array>
#include <stdexcept>
#include <string>
#include <string_view>

namespace aldibas {
namespace {
struct Topic {
    const wchar_t* title;
    std::wstring_view text;
};

constexpr std::array topics{
    Topic{L"基本操作", LR"(画像を開く・作る

・Ctrl+O で画像を開きます。エクスプローラーから画像をウィンドウへドラッグしても開けます。
・Ctrl+N で幅、高さ、ビット深度を指定して新規画像を作ります。白紙を透明にするには「透明な背景（オフなら白）」をオンにします。
・画像はタブで切り替えます。Ctrl+S で保存、Ctrl+Z で取り消し、Ctrl+Shift+Z でやり直しができます。

編集範囲と表示

・「編集」から矩形、楕円、多角形、近似色で範囲を選べます。選択に対応する編集操作は、その範囲に適用されます。
・Ctrl+A は画像を画面に合わせます。Ctrl+D の「画像情報…」では、画像サイズ、ビット深度、アルファチャンネルの有無を確認できます。
・保存形式や画質、色数を指定するには「ファイル → パラメータを変更して保存…」を使います。)"},
    Topic{L"SVGを取り込む", LR"(「ファイル → 開く…」でSVGを選ぶか、ウィンドウへドロップします。

・「SVGの取り込み（8bit描画）」で幅と高さを入力し、プレビューを確認して「取り込む」を押します。元の透明・半透明を保持し、別の未保存タブが開きます。Ctrl+Sを押すと保存先とPNG出力設定（8bit／16bit）を選んで保存できます。
・白などで塗られた背景は「背景を透明にする」をオンにしてプレビューの背景をクリックします。許容差で対象を調整できます。大きさを変更したら背景を選び直してください。
・描画や背景の透明化の最中は進捗バーを表示します。「中止」かEscを押すと、処理を切り上げて取り込み画面を閉じます。
・対応外の要素が見つかると、検査結果に要素名と分かる範囲で行・列・IDを表示します。
)"
#ifdef ALDIBAS_RESVG
    L"・描画ライブラリから警告が出た場合は「検査結果…」で原文を確認できます。\n"
    L"・一部の文字・矢印・ドロップシャドウを含む静止SVGも読み込めます。描画にはWindowsにあるフォントを使います。外部素材やスタイルシートの読み込みには対応していません。"},
#else
    L"・図形、パス、グラデーション、クリップを使った静止SVGに対応します。文字はパスへ変換し、スタイルシートや外部素材を使わないSVGとして保存してください。"},
#endif
    Topic{L"背景を透明にする", LR"(白などで塗られた背景を透明にする

1. 「編集 → 近似色で選択…」を選び、透明にしたい背景をクリックします。
2. 背景が離れた場所にもある場合は「クリック位置につながる領域のみ」をオフにします。同じ色の被写体まで選ばれる場合は、連続領域だけを選ぶか、許容差を下げます。
3. 「編集 → 選択範囲の合成 → 選択範囲を反転」で残したい部分を選びます。
4. Ctrl+C のあと Ctrl+V を押します。新しいタブが開き、コピーした選択範囲の外側が透明になります。画像サイズは残した部分の外接矩形まで縮まる場合があります。

「透明色を保持」は、元画像にある透明度を減色・保存に反映する設定です。白い背景を透明にする場合は、先に上の操作を行います。GIFで保存する手順は「透明色付きGIF」を参照してください。)"},
    Topic{L"減色の使い方", LR"(編集画像を減色する

1. 「編集 → 画像を減色…」を開きます。
2. 透過方式で「PNG-8（半透明）」または「GIF（二値透過）」を選びます。
3. 色数（2～256）と拡散強度（0～100%）を指定します。半透明や透明色が必要な場合は「透明色を保持」をオンにします。「蛇行走査」をオンにすると行ごとに誤差拡散の向きを交互に変え、斜めの模様を抑えます。
4. プレビューを確認して「適用」を押します。Ctrl+Z で減色前に戻せます。

保存時に減色する

「ファイル → パラメータを変更して保存…」でGIFまたはPNGを選びます。PNGの場合は「256色パレット」を選びます。「Oklab知覚減色」をオンにすると、色数と拡散強度、蛇行走査を指定できます。0%は誤差拡散を行わず、値を上げると色の階調を細かな点で表現します。)"},
    Topic{L"透明色付きGIF", LR"(フルカラー画像から透明色付きGIFを作る

1. 透明な部分を含む画像を開きます。背景が塗られている場合は「背景を透明にする」を参照してください。
2. 「ファイル → パラメータを変更して保存…」でGIFを選びます。
3. 「透明色を保持」をオンにします。色数を指定するには「Oklab知覚減色」をオンにします。
4. プレビューを確認して保存します。

透明に割り当てる画素は、不透明度が50%未満の画素です。50%以上の画素は不透明になります。

256色GIFで透過を使う場合、256枠のうち1枠は透明色です。残りの不透明色は最大255色です。Oklab知覚減色で色数を指定する場合も、透明色は指定した色数に含まれます。)"},
    Topic{L"半透明PNG", LR"(アルファチャンネル付きのフルカラーPNG（RGBA）

・半透明を持つ画像は、PNGの詳細保存で「フルカラー（PNG）」を選ぶと、画素ごとのアルファ値を持つPNGにできます。
・先に色を減らしたい場合は「編集 → 画像を減色…」で「PNG-8（半透明）」と「透明色を保持」を選んで適用し、その後「フルカラー（PNG）」で保存します。この場合は減色後のアルファ値を保存します。

半透明を持つパレット形式のPNG（PNG-8）

・PNGの詳細保存で「256色パレット」「Oklab知覚減色」「透明色を保持」を選びます。
・色と透明度の組み合わせは最大256種類です。半透明の階調も減色の対象になります。

GIF用の二値透過を適用した画像には元の半透明が残っていません。半透明を使う場合は、元画像か、減色を取り消した状態から作業してください。)"},
    Topic{L"文字を入れる", LR"(「編集 → 文字入れ…」で、画像に文字を重ねます。

・テキストを入力し、フォント、文字色、サイズを選びます。よく使うフォントは「お気に入り登録」「登録解除」で一覧の上部にまとめられます。文字間隔、文字幅、行間隔、左・中央・右寄せも調整できます。
・枠の内側をドラッグすると移動し、四隅をドラッグすると枠を広げたり縮めたりできます。余白は上下左右を個別に指定でき、負の値も使えます。
・「背景を塗る」をオンにすると、枠の背景色と不透明度を指定できます。「平均色スポイト」をオンにして画像上で2×2画素以上の範囲をドラッグすると、不透明度で重み付けした平均色が背景色になります（完全に透明な画素は平均から除外されます）。
・ドロップシャドウの設定を含めて台紙で確認し、「適用」で確定します。Ctrl+Z で1回の取り消しができます。)"},
    Topic{L"動画とアニメーションの書き出し", LR"(「ファイル → 動画から画像を取り込む…」で、H.264のSDR MP4またはGIFを開きます。MP4はウィンドウへドラッグ＆ドロップして開くこともできます。再生は無音です。

静止画を取り込む

・再生を一時停止します。スライダーで時刻を移動し、「次のコマ」で1コマ進められます。
・「このコマを新しい画像へ」を押すと、表示中のコマを元の解像度で別タブに開きます。

アニメーションを書き出す

・「開始に設定」「終了に設定」で区間を指定します。幅、fps、ループを調整し、形式を選んで「書き出す…」を押します。
・「アニメーションGIF」では色数とディザリングを設定できます。「アニメーションPNG」はフルカラーと透過を保ち、拡張子 .png で保存します。再生にはAPNG対応のビューアーを使います。
・MP4を開くにはWindowsのMedia Foundationが必要です。Windows Nで使えない場合はMedia Feature Packを確認してください。)"}
};

bool showTopic(HWND dialog,size_t index) {
    std::wstring display;
    for(wchar_t ch:topics[index].text) {
        if(ch==L'\n') display+=L'\r';
        display+=ch;
    }
    const auto body=GetDlgItem(dialog,IDC_USER_HELP_BODY);
    if(!SetWindowTextW(body,display.c_str())) return false;
    SendMessageW(body,EM_SETSEL,0,0);
    SendMessageW(body,EM_SCROLLCARET,0,0);
    return true;
}

INT_PTR CALLBACK procedure(HWND dialog,UINT message,WPARAM w,LPARAM) {
    try {
        switch(message) {
        case WM_INITDIALOG:
            for(const auto& topic:topics)
                if(SendDlgItemMessageW(dialog,IDC_USER_HELP_TOPICS,LB_ADDSTRING,0,reinterpret_cast<LPARAM>(topic.title))<0)
                    throw std::runtime_error("使い方の目次を表示できません。");
            SendDlgItemMessageW(dialog,IDC_USER_HELP_TOPICS,LB_SETCURSEL,0,0);
            if(!showTopic(dialog,0)) throw std::runtime_error("使い方を表示できません。");
            return TRUE;
        case WM_COMMAND:
            if(LOWORD(w)==IDOK || LOWORD(w)==IDCANCEL) {
                EndDialog(dialog,IDOK);
                return TRUE;
            }
            if(LOWORD(w)==IDC_USER_HELP_TOPICS && HIWORD(w)==LBN_SELCHANGE) {
                const auto selection=SendDlgItemMessageW(dialog,IDC_USER_HELP_TOPICS,LB_GETCURSEL,0,0);
                if(selection>=0 && size_t(selection)<topics.size() && !showTopic(dialog,size_t(selection)))
                    throw std::runtime_error("使い方を表示できません。");
                return TRUE;
            }
            break;
        case WM_CLOSE:
            EndDialog(dialog,IDOK);
            return TRUE;
        }
    } catch(const std::exception&) {
        EndDialog(dialog,-2);
        return TRUE;
    }
    return FALSE;
}
}

void showUserHelp(HWND owner) {
    if(appDialogBox(GetModuleHandleW(nullptr),MAKEINTRESOURCEW(IDD_USER_HELP),owner,procedure,0)<0)
        throw std::runtime_error("使い方の画面を開けません。");
}
}
