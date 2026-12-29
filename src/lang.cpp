// 表示言語（UI の文字の表）
#include "lang.h"

namespace {

int g_lang = kLangJa;

// 1行 = 1つの文字。列は Lang の順（日本語, English, Français, Deutsch, Italiano, 简体中文, Español, 한국어）。
// メニューの & はキーボードで選ぶ文字（同じメニューの中で重ならないようにしてある）。
// Tab の後ろはショートカットの表示（Windows のその言語での書き方：Strg、Maj、Umschalt など）
const wchar_t* const kText[S_COUNT][kLangCount] = {
    // ---- ファイル ----
    { L"ファイル(&F)", L"&File", L"&Fichier", L"&Datei", L"&File", L"文件(&F)", L"&Archivo",
      L"파일(&F)" },
    { L"開く(&O)...\tCtrl+O", L"&Open...\tCtrl+O", L"&Ouvrir...\tCtrl+O", L"Ö&ffnen...\tStrg+O",
      L"&Apri...\tCtrl+O", L"打开(&O)...\tCtrl+O", L"&Abrir...\tCtrl+O",
      L"열기(&O)...\tCtrl+O" },
    { L"最近使ったファイル(&F)", L"Open R&ecent", L"Fichiers ré&cents", L"&Zuletzt geöffnet",
      L"&File recenti", L"最近打开的文件(&F)", L"Abrir recien&te",
      L"최근에 사용한 파일(&F)" },
    { L"(なし)", L"(Empty)", L"(Vide)", L"(Leer)", L"(Vuoto)", L"(无)", L"(Vacío)",
      L"(없음)" },
    { L"一覧を消去(&C)", L"&Clear Items", L"&Effacer la liste", L"Liste &leeren",
      L"&Cancella elenco", L"清除列表(&C)", L"&Borrar lista",
      L"목록 지우기(&C)" },
    { L"新しいウィンドウ(&N)\tCtrl+N", L"&New Window\tCtrl+N", L"&Nouvelle fenêtre\tCtrl+N",
      L"&Neues Fenster\tStrg+N", L"&Nuova finestra\tCtrl+N", L"新建窗口(&N)\tCtrl+N",
      L"&Nueva ventana\tCtrl+N",
      L"새 창(&N)\tCtrl+N" },
    { L"再読み込み(&R)\tF5", L"&Reload\tF5", L"&Recharger\tF5", L"Neu &laden\tF5",
      L"&Ricarica\tF5", L"重新加载(&R)\tF5", L"&Recargar\tF5",
      L"새로 고침(&R)\tF5" },
    { L"閉じたタブを開き直す(&T)\tCtrl+Shift+T", L"Reopen Closed &Tab\tCtrl+Shift+T",
      L"Rou&vrir l'onglet fermé\tCtrl+Maj+T", L"Geschlossenen &Tab wieder öffnen\tStrg+Umschalt+T",
      L"Riapri &scheda chiusa\tCtrl+Maiusc+T", L"重新打开关闭的标签页(&T)\tCtrl+Shift+T",
      L"Reabrir &pestaña cerrada\tCtrl+Mayús+T",
      L"닫은 탭 다시 열기(&T)\tCtrl+Shift+T" },
    { L"タブを閉じる(&W)\tCtrl+W", L"&Close Tab\tCtrl+W", L"&Fermer l'onglet\tCtrl+W",
      L"Tab &schließen\tStrg+W", L"&Chiudi scheda\tCtrl+W", L"关闭标签页(&W)\tCtrl+W",
      L"&Cerrar pestaña\tCtrl+W",
      L"탭 닫기(&W)\tCtrl+W" },
    { L"ウィンドウを閉じる\tCtrl+Shift+W", L"Close Window\tCtrl+Shift+W",
      L"Fermer la fenêtre\tCtrl+Maj+W", L"Fenster schließen\tStrg+Umschalt+W",
      L"Chiudi finestra\tCtrl+Maiusc+W", L"关闭窗口\tCtrl+Shift+W", L"Cerrar ventana\tCtrl+Mayús+W",
      L"창 닫기\tCtrl+Shift+W" },
    { L"印刷(&P)...\tCtrl+P", L"&Print...\tCtrl+P", L"&Imprimer...\tCtrl+P", L"&Drucken...\tStrg+P",
      L"Stam&pa...\tCtrl+P", L"打印(&P)...\tCtrl+P", L"&Imprimir...\tCtrl+P",
      L"인쇄(&P)...\tCtrl+P" },
    { L"終了(&X)", L"E&xit", L"&Quitter", L"&Beenden", L"&Esci", L"退出(&X)", L"&Salir",
      L"끝내기(&X)" },

    // ---- 編集 ----
    { L"編集(&E)", L"&Edit", L"É&dition", L"&Bearbeiten", L"&Modifica", L"编辑(&E)", L"&Edición",
      L"편집(&E)" },
    { L"コピー(&C)\tCtrl+C", L"&Copy\tCtrl+C", L"&Copier\tCtrl+C", L"&Kopieren\tStrg+C",
      L"&Copia\tCtrl+C", L"复制(&C)\tCtrl+C", L"&Copiar\tCtrl+C",
      L"복사(&C)\tCtrl+C" },
    { L"すべて選択(&A)\tCtrl+A", L"Select &All\tCtrl+A", L"&Tout sélectionner\tCtrl+A",
      L"&Alles auswählen\tStrg+A", L"&Seleziona tutto\tCtrl+A", L"全选(&A)\tCtrl+A",
      L"Seleccionar &todo\tCtrl+A",
      L"모두 선택(&A)\tCtrl+A" },
    { L"検索(&F)\tCtrl+F", L"&Find\tCtrl+F", L"&Rechercher\tCtrl+F", L"&Suchen\tStrg+F",
      L"&Trova\tCtrl+F", L"查找(&F)\tCtrl+F", L"&Buscar\tCtrl+F",
      L"찾기(&F)\tCtrl+F" },
    { L"次を検索(&N)\tF3", L"Find &Next\tF3", L"Rechercher le &suivant\tF3", L"&Weitersuchen\tF3",
      L"Trova s&uccessivo\tF3", L"查找下一个(&N)\tF3", L"Buscar &siguiente\tF3",
      L"다음 찾기(&N)\tF3" },
    { L"前を検索(&P)\tShift+F3", L"Find &Previous\tShift+F3", L"Rechercher le &précédent\tMaj+F3",
      L"&Rückwärts suchen\tUmschalt+F3", L"Trova &precedente\tMaiusc+F3", L"查找上一个(&P)\tShift+F3",
      L"Buscar &anterior\tMayús+F3",
      L"이전 찾기(&P)\tShift+F3" },

    // ---- 表示 ----
    { L"表示(&V)", L"&View", L"&Affichage", L"&Ansicht", L"&Visualizza", L"查看(&V)", L"&Ver",
      L"보기(&V)" },
    { L"拡大(&I)\tCtrl++", L"Zoom &In\tCtrl++", L"&Zoom avant\tCtrl++", L"Ver&größern\tStrg++",
      L"&Ingrandisci\tCtrl++", L"放大(&I)\tCtrl++", L"&Ampliar\tCtrl++",
      L"확대(&I)\tCtrl++" },
    { L"縮小(&O)\tCtrl+-", L"Zoom &Out\tCtrl+-", L"Zoom a&rrière\tCtrl+-", L"Ver&kleinern\tStrg+-",
      L"&Riduci\tCtrl+-", L"缩小(&O)\tCtrl+-", L"&Reducir\tCtrl+-",
      L"축소(&O)\tCtrl+-" },
    { L"元の大きさ(&R)\tCtrl+0", L"&Reset Zoom\tCtrl+0", L"&Taille normale\tCtrl+0",
      L"&Originalgröße\tStrg+0", L"&Dimensioni originali\tCtrl+0", L"重置缩放(&R)\tCtrl+0",
      L"&Tamaño original\tCtrl+0",
      L"원래 크기(&R)\tCtrl+0" },
    { L"次のタブ\tCtrl+Tab", L"Next Tab\tCtrl+Tab", L"Onglet suivant\tCtrl+Tab",
      L"Nächster Tab\tStrg+Tab", L"Scheda successiva\tCtrl+Tab", L"下一个标签页\tCtrl+Tab",
      L"Pestaña siguiente\tCtrl+Tab",
      L"다음 탭\tCtrl+Tab" },
    { L"前のタブ\tCtrl+Shift+Tab", L"Previous Tab\tCtrl+Shift+Tab", L"Onglet précédent\tCtrl+Maj+Tab",
      L"Vorheriger Tab\tStrg+Umschalt+Tab", L"Scheda precedente\tCtrl+Maiusc+Tab",
      L"上一个标签页\tCtrl+Shift+Tab", L"Pestaña anterior\tCtrl+Mayús+Tab",
      L"이전 탭\tCtrl+Shift+Tab" },

    // ---- 設定 ----
    { L"設定(&S)", L"&Settings", L"&Paramètres", L"&Einstellungen", L"&Impostazioni", L"设置(&S)",
      L"&Configuración",
      L"설정(&S)" },
    { L"テーマ(&T)", L"&Theme", L"&Thème", L"&Design", L"&Tema", L"主题(&T)", L"&Tema",
      L"테마(&T)" },
    { L"ライト(&L)", L"&Light", L"&Clair", L"&Hell", L"&Chiaro", L"浅色(&L)", L"&Claro",
      L"라이트(&L)" },
    { L"ダーク(&D)", L"&Dark", L"&Sombre", L"&Dunkel", L"&Scuro", L"深色(&D)", L"&Oscuro",
      L"다크(&D)" },
    { L"Windows に合わせる(&W)", L"Use &Windows Setting", L"Suivre &Windows", L"Wie &Windows",
      L"Come &Windows", L"跟随 Windows(&W)", L"Igual que &Windows",
      L"Windows 설정에 맞추기(&W)" },
    { L"フォント(&F)...", L"&Font...", L"&Police...", L"&Schriftart...", L"&Carattere...",
      L"字体(&F)...", L"&Fuente...",
      L"글꼴(&F)..." },
    { L"コードのフォント(&O)...", L"C&ode Font...", L"Police du c&ode...", L"C&ode-Schriftart...",
      L"Carattere del c&odice...", L"代码字体(&O)...", L"Fuente de c&ódigo...",
      L"코드 글꼴(&O)..." },
    { L"基準の色(&C)...", L"Accent &Color...", L"&Couleur d'accent...", L"&Akzentfarbe...",
      L"Colore &principale...", L"强调色(&C)...", L"&Color de énfasis...",
      L"강조 색(&C)..." },
    { L"言語(&L)", L"&Language", L"&Langue", L"Sp&rache", L"&Lingua", L"语言(&L)", L"&Idioma",
      L"언어(&L)" },
    { L"前回のファイルを開き直す(&R)", L"Reopen Files from Last &Session",
      L"Rouvrir les fichiers de la dernière &session", L"Letzte Dateien beim Start ö&ffnen",
      L"Riapri i file dell'ultima &sessione", L"启动时打开上次的文件(&R)",
      L"Reabrir archivos de la última &sesión",
      L"시작할 때 이전 파일 다시 열기(&R)" },
    { L"デフォルトに戻す(&D)", L"&Restore Defaults", L"&Rétablir les valeurs par défaut",
      L"Auf Standard &zurücksetzen", L"&Ripristina predefiniti", L"恢复默认设置(&D)",
      L"&Restablecer valores predeterminados",
      L"기본값으로 되돌리기(&D)" },

    // ---- ヘルプ ----
    { L"ヘルプ(&H)", L"&Help", L"Aid&e", L"&Hilfe", L"&Guida", L"帮助(&H)", L"Ay&uda",
      L"도움말(&H)" },
    { L"GitHub で最新版を確認(&U)", L"Check for &Updates on GitHub",
      L"&Rechercher les mises à jour sur GitHub", L"Auf GitHub nach &Updates suchen",
      L"Cerca a&ggiornamenti su GitHub", L"在 GitHub 上检查更新(&U)",
      L"&Buscar actualizaciones en GitHub",
      L"GitHub에서 최신 버전 확인(&U)" },
    { L"{app} について(&A)", L"&About {app}", L"À &propos de {app}", L"&Über {app}",
      L"&Informazioni su {app}", L"关于 {app}(&A)", L"&Acerca de {app}",
      L"{app} 정보(&A)" },

    // ---- メッセージなど ----
    { L"ファイルを開けませんでした。", L"Couldn't open the file.", L"Impossible d'ouvrir le fichier.",
      L"Die Datei konnte nicht geöffnet werden.", L"Impossibile aprire il file.", L"无法打开文件。",
      L"No se pudo abrir el archivo.",
      L"파일을 열 수 없습니다." },
    { L"すべてのファイル", L"All Files", L"Tous les fichiers", L"Alle Dateien", L"Tutti i file",
      L"所有文件", L"Todos los archivos",
      L"모든 파일" },
    { L"ファイルを読み直せませんでした。", L"Couldn't reload the file.",
      L"Impossible de recharger le fichier.", L"Die Datei konnte nicht neu geladen werden.",
      L"Impossibile ricaricare il file.", L"无法重新加载文件。", L"No se pudo recargar el archivo.",
      L"파일을 다시 불러올 수 없습니다." },
    { L"リンク先の見出しが見つかりませんでした。", L"The linked heading wasn't found.",
      L"Le titre ciblé par le lien est introuvable.", L"Die verlinkte Überschrift wurde nicht gefunden.",
      L"Il titolo collegato non è stato trovato.", L"找不到链接的标题。",
      L"No se encontró el encabezado del enlace.",
      L"링크가 가리키는 제목을 찾을 수 없습니다." },
    { L"リンク先が見つかりませんでした。", L"The link target wasn't found.",
      L"La cible du lien est introuvable.", L"Das Linkziel wurde nicht gefunden.",
      L"La destinazione del collegamento non è stata trovata.", L"找不到链接目标。",
      L"No se encontró el destino del enlace.",
      L"링크 대상을 찾을 수 없습니다." },
    { L"設定を保存できませんでした。\n{app} のフォルダに書き込む権限がありません。\n{dir}\n\n"
      L"設定を保存するには、{app} を書き込めるフォルダ（ドキュメントの中など）へ移してください。\n"
      L"今回の変更は、閉じるまでは使えます。",
      L"Couldn't save the settings.\nYou don't have permission to write to the {app} folder.\n{dir}\n\n"
      L"To save settings, move {app} to a folder you can write to (such as Documents).\n"
      L"Your changes stay in effect until you close the app.",
      L"Impossible d'enregistrer les paramètres.\n"
      L"Vous n'avez pas l'autorisation d'écrire dans le dossier de {app}.\n{dir}\n\n"
      L"Pour enregistrer les paramètres, déplacez {app} dans un dossier accessible en écriture "
      L"(par exemple Documents).\nVos modifications restent actives jusqu'à la fermeture.",
      L"Die Einstellungen konnten nicht gespeichert werden.\n"
      L"Sie haben keine Schreibberechtigung für den Ordner von {app}.\n{dir}\n\n"
      L"Um die Einstellungen zu speichern, verschieben Sie {app} in einen Ordner mit Schreibrechten "
      L"(z. B. „Dokumente“).\nIhre Änderungen gelten bis zum Schließen.",
      L"Impossibile salvare le impostazioni.\n"
      L"Non hai l'autorizzazione per scrivere nella cartella di {app}.\n{dir}\n\n"
      L"Per salvare le impostazioni, sposta {app} in una cartella in cui puoi scrivere "
      L"(ad esempio Documenti).\nLe modifiche restano valide fino alla chiusura.",
      L"无法保存设置。\n没有写入 {app} 所在文件夹的权限。\n{dir}\n\n"
      L"要保存设置，请将 {app} 移动到可写入的文件夹（例如“文档”）。\n本次更改在关闭前仍然有效。",
      L"No se pudo guardar la configuración.\n"
      L"No tienes permiso para escribir en la carpeta de {app}.\n{dir}\n\n"
      L"Para guardar la configuración, mueve {app} a una carpeta en la que puedas escribir "
      L"(por ejemplo, Documentos).\nLos cambios seguirán aplicados hasta que cierres la aplicación.",
      L"설정을 저장할 수 없습니다.\n{app} 폴더에 쓸 수 있는 권한이 없습니다.\n{dir}\n\n"
      L"설정을 저장하려면 {app} 파일을 쓰기 가능한 폴더(예: 문서)로 옮겨 주세요.\n"
      L"이번에 변경한 설정은 프로그램을 닫을 때까지 유지됩니다." },
    { L"設定をすべてデフォルトに戻しますか？", L"Restore all settings to their defaults?",
      L"Rétablir tous les paramètres par défaut ?", L"Alle Einstellungen auf Standard zurücksetzen?",
      L"Ripristinare tutte le impostazioni predefinite?", L"要将所有设置恢复为默认值吗？",
      L"¿Restablecer toda la configuración a los valores predeterminados?",
      L"모든 설정을 기본값으로 되돌리시겠습니까?" },
    { L"バージョン", L"Version", L"Version", L"Version", L"Versione", L"版本", L"Versión",
      L"버전" },
    { L"タブで開ける軽量 Markdown ビューア", L"A lightweight tabbed Markdown viewer",
      L"Une visionneuse Markdown légère à onglets", L"Ein schlanker Markdown-Viewer mit Tabs",
      L"Un visualizzatore Markdown leggero a schede", L"轻量级多标签 Markdown 查看器",
      L"Un visor de Markdown ligero con pestañas",
      L"탭으로 여는 가벼운 Markdown 뷰어" },
    { L"Markdown ファイルをここにドロップしてください\nCtrl+O でも開けます",
      L"Drop a Markdown file here\nor press Ctrl+O to open one",
      L"Déposez un fichier Markdown ici\nou appuyez sur Ctrl+O pour l'ouvrir",
      L"Markdown-Datei hierher ziehen\noder mit Strg+O öffnen",
      L"Trascina qui un file Markdown\noppure premi Ctrl+O per aprirlo",
      L"将 Markdown 文件拖放到此处\n也可以按 Ctrl+O 打开",
      L"Arrastra aquí un archivo Markdown\no pulsa Ctrl+O para abrirlo",
      L"Markdown 파일을 여기에 끌어다 놓으세요\nCtrl+O를 눌러 열 수도 있습니다" },
    { L"画像", L"Image", L"Image", L"Bild", L"Immagine", L"图片", L"Imagen",
      L"이미지" },
    { L"画像が見つかりません: ", L"Image not found: ", L"Image introuvable : ",
      L"Bild nicht gefunden: ", L"Immagine non trovata: ", L"找不到图片：",
      L"No se encontró la imagen: ",
      L"이미지를 찾을 수 없습니다: " },
    { L"印刷できませんでした。", L"Could not print.", L"Impossible d'imprimer.",
      L"Drucken fehlgeschlagen.", L"Impossibile stampare.", L"无法打印。", L"No se pudo imprimir.",
      L"인쇄할 수 없습니다." },
};

const wchar_t* const kNames[kLangCount] = {
    L"日本語", L"English", L"Français", L"Deutsch", L"Italiano", L"简体中文", L"Español", L"한국어" };
const wchar_t* const kCodes[kLangCount] = { L"ja", L"en", L"fr", L"de", L"it", L"zh", L"es", L"ko" };

int SystemLanguage() {
    switch (PRIMARYLANGID(GetUserDefaultUILanguage())) {
    case LANG_JAPANESE: return kLangJa;
    case LANG_FRENCH:   return kLangFr;
    case LANG_GERMAN:   return kLangDe;
    case LANG_ITALIAN:  return kLangIt;
    case LANG_CHINESE:  return kLangZh;   // 繁体字の地域も、いまは簡体字で表示する
    case LANG_SPANISH:  return kLangEs;
    case LANG_KOREAN:   return kLangKo;
    default:            return kLangEn;
    }
}

void ReplaceAll(std::wstring& s, const wchar_t* key, const std::wstring& val) {
    if (!key) return;
    const size_t n = wcslen(key);
    for (size_t p = s.find(key); p != std::wstring::npos; p = s.find(key, p + val.size()))
        s.replace(p, n, val);
}

} // namespace

void SetLanguage(int setting) {
    g_lang = (setting >= 0 && setting < kLangCount) ? setting : SystemLanguage();
}

int CurrentLanguage() { return g_lang; }

const wchar_t* LanguageName(int lang) {
    return (lang >= 0 && lang < kLangCount) ? kNames[lang] : L"";
}

const wchar_t* LanguageCode(int lang) {
    return (lang >= 0 && lang < kLangCount) ? kCodes[lang] : L"system";
}

int LanguageFromCode(const std::wstring& code) {
    for (int i = 0; i < kLangCount; ++i)
        if (lstrcmpiW(code.c_str(), kCodes[i]) == 0) return i;
    return kLangSystem;
}

const wchar_t* T(StrId id) {
    return (id >= 0 && id < S_COUNT) ? kText[id][g_lang] : L"";
}

std::wstring Tf(StrId id, const wchar_t* key1, const std::wstring& val1,
                const wchar_t* key2, const std::wstring& val2) {
    std::wstring s = T(id);
    ReplaceAll(s, key1, val1);
    ReplaceAll(s, key2, val2);
    return s;
}

std::wstring StripMenuText(const std::wstring& src) {
    std::wstring s = src.substr(0, src.find(L'\t'));
    size_t p = s.find(L"(&");   // 日本語・中国語・韓国語の "(&A)"
    if (p != std::wstring::npos && p + 3 < s.size() + 1 && s.find(L')', p) != std::wstring::npos)
        s.erase(p, s.find(L')', p) - p + 1);
    std::wstring out;
    for (wchar_t c : s) if (c != L'&') out += c;
    while (!out.empty() && out.back() == L' ') out.pop_back();
    return out;
}

const wchar_t* UiFaceForLanguage() {
    // 日本語と中国語は同じ漢字でも形が違うので、その言語の書体で描く
    if (g_lang == kLangJa) return L"Yu Gothic UI";
    if (g_lang == kLangZh) return L"Microsoft YaHei UI";
    if (g_lang == kLangKo) return L"Malgun Gothic";   // ハングルの書体
    return nullptr;
}
