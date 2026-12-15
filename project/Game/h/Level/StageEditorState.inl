/** @file StageEditorState.inl
 *  @brief ステージエディタが保持するレベルと編集操作の状態
 */
    std::string levelPath_;
    engine::graphics::ModelCommon* modelCommon_ = nullptr;
    engine::graphics::Camera* camera_ = nullptr;
    StageEditorViewport viewport_;

    std::vector<ObjectEntry> objects_;
    std::vector<Vector3> openedGatePositions_; // 開き始めた扉の足元の通知
    std::vector<TriggerVolume> triggers_;
    std::vector<CheckpointDesc> checkpoints_;

    // レベルJSONに属さないランタイム実体（Player/Enemy等）への参照RegisterExternalEntity()で登録される
    /** @brief RegisterExternalEntity()で登録された、レベルJSON外のランタイム実体（Player等）への参照1件 */
    using ExternalEntityRef = stageEditor::ExternalEntityRef;
    std::vector<ExternalEntityRef> externalEntities_;

    // トリガーのspawnsWaterSplash成立時にシーン側の演出を呼ぶためのコールバック（SetWaterSplashCallback()で登録）
    std::function<void(const Vector3&)> onWaterSplashRequested_;
    // レベルの空の画像が変わった時にシーンの空を差し替えるためのコールバック（SetSkyChangedCallback()で登録）
    std::function<void(const std::string&)> onSkyChanged_;

    // 実体はModelManagerが所有・共有する（GetOrLoadModel()参照）、ここは非所有の高速参照用
    std::map<std::string, engine::graphics::Model*> modelCache_;

    Vector3 playerSpawn_ = { };
    Vector3 enemySpawn_ = { };
    std::string sky_; ///< レベルJSONの空の画像（エディタでは編集せず、保存で消えないよう持っておく）
    std::string gameMode_; ///< レベルのゲームの型の id（空なら横スクロール）
    std::vector<PathPointDesc> path_; ///< 道に沿って進む型の道（通る順）
    int selectedPathPoint_ = -1; ///< 道の一覧で選んでいる点（-1 なら無し）
    int draggingPathPoint_ = -1; ///< ビューで掴んでいる道の点（-1 なら無し）
    engine::Input* input_ = nullptr; ///< 最後に Update で受け取った入力（操作の表をキーの名前で出すのに使う）
    Vector3 pathDragOffset_ = { }; ///< 掴んだ時の、点とマウスの下の地面との差（掴んだ所が飛ばないように）
    char templateLevelName_[textBufferCapacity::kIdentifier] = "my_stage"; ///< お手本から作るレベルの名前
    GameModeDesc modeDraft_; ///< 作っている途中の型
    bool modeDraftOpen_ = false; ///< 型を作る欄で作っている途中か
    char modeDraftId_[textBufferCapacity::kIdentifier] = { }; ///< 作っている型のファイルの名前
    char modeDraftName_[textBufferCapacity::kName] = { }; ///< 作っている型の名前
    char modeDraftDescription_[textBufferCapacity::kParagraph] = { }; ///< 作っている型の説明
    std::string comment_; ///< レベルJSONの説明書き（_comment、同じく保存で消えないよう持っておく）

    // レベルに紐付いたノードグラフ（レベルJSONのgraphPath/flagGraphs）、実行はlevelGraphs_が担う
    std::string graphPath_;
    std::vector<FlagGraphBinding> flagGraphs_;
    LevelGraphRunner levelGraphs_;

    static inline StageEditor* sActiveEditor = nullptr; // GetActive()用、Open()で設定、Finalize()で解除

    // F2で表示/非表示（GraphEditorのF1と違い、ゲーム画面を隠さない小窓パネル構成）
    bool visible_ = false;
    bool viewportFocusMode_ = false; // 編集パネルを隠してゲーム画面とギズモの確認領域を広げる
    uint64_t previewTextureId_ = 0;
    float previewU0_ = 0.0f, previewV0_ = 0.0f, previewU1_ = 1.0f, previewV1_ = 1.0f;
    bool playTestMode_ = false; // パネルを表示したままゲームを動かすテスト状態を保持する
    bool gameplayHeld_ = false; ///< SetGameplayHeld() でゲームの進行を止めている間 true
    bool enemiesAvoidPlayer_ = false; ///< SetEnemiesAvoidPlayer() で敵をプレイヤーからも離す間 true
    bool enemiesBlockedByBombs_ = true; ///< SetEnemiesBlockedByBombs() で敵を爆弾の外へ押し戻す間 true
    float savedTimeScale_ = 1.0f;
    bool showUIText_ = true; // falseなら編集中だけui_textのマーカーと実表示を隠す（配置物の陰になって邪魔な時用）

    SelKind selKind_ = SelKind::kNone;
    int selIndex_ = -1;
    std::vector<int> selectedObjectIndices_; // Ctrl選択した配置物を一括削除・複製するために保持する

    int nextSerial_ = 0; // 新規オブジェクト/トリガーの名前生成用

    bool objectsDrawnThisFrame_ = false; // DrawObjects()の二重呼び出し防止用（UpdateObjects()で毎フレームリセット）
    engine::graphics::Object3dRenderQueue staticDrawList_; // 今フレーム描く配置物の見た目（毎フレーム詰め直して並べ替える、確保は使い回す）

    /** @brief 配置物の見た目を描く、数が多ければ何本かに分けて、別々のスレッドでバンドルへ記録する */
    void DrawStaticObjects();
    /** @brief 背景を除く表示モデルを指定した描画パスへ渡す */
    void DrawForegroundModels(void (engine::graphics::Object3d::*draw)());

    std::string statusMessage_;
    float statusTimer_ = 0.0f;

    /** @brief 現在の編集内容を指定パスへ書き出す */
    bool SaveToPath(const std::string& path) const;

    /** @brief 読み込み済みレベルの実体を依存関係に沿った順序で破棄する */
    void ReleaseLevelResources(bool releaseExternalEntities);

    /** @brief 配置物を今フレーム描くか（回収済み・破壊済み・点滅で消えている間・落下中の床などは描かない） */
    bool IsEntryDrawable(const ObjectEntry& entry) const;
    /** @brief 今フレーム描く配置物すべてに visit を呼ぶ */
    void VisitDrawableEntries(const std::function<void(ObjectEntry&)>& visit);

    /**
     * @brief このレベルが自分で立てるフラグ（トリガーのflag、condition_<名前>、pickup_<名前>、broken_<名前>）をfalseへ戻す
     * @note GameFlagsはシーンをまたいで残るため、同じレベルを再度開いた時に前回の進行状態（区画到達・回収済み等）が
     * 持ち越されないようにする、他レベルやグラフが立てた進行フラグには触れない（Open()から呼ぶ）
     */
    void ResetLevelLocalFlags(const LevelData& data);

#ifdef USE_IMGUI
    /** @brief 配置物を単独選択または追加選択し、操作対象を同期する */
    void SelectClickedObject(int index, bool additive);
    /** @brief 接続フラグの発行元を検索し、最初に一致したトリガーまたは条件のワールド位置を返す */
    bool FindEventSourcePosition(const std::string& flag, Vector3& position) const;

    // Undo/Redo（GraphEditorと同じスナップショット方式、Ctrl+Z/Ctrl+Y）
    // ObjectEntryは実体(unique_ptr)を持ちコピーできないため、Save()の保存対象と同じdescだけを控え、
    // 復元時はRegenerateInstances()で実体を作り直す（modelCache_は生きているので再構築は軽い）
    /** @brief 履歴に控える画面UIの位置項目1件ぶんの座標 */
    using UIPositionRecord = stageEditor::UIPositionRecord;
    using LevelSnapshot = stageEditor::LevelSnapshot;
    /**
     * @brief 現在の配置物・トリガー・チェックポイント・スポーン位置からUndo用スナップショットを構築する
     * @return Undo/Redoスタックへ積む、descのみのコピー
     */
    LevelSnapshot MakeSnapshot() const;
    /** @brief スナップショットの内容へ丸ごと戻す（敵のHPやトリガーの成立済み状態はリセットされる） */
    void ApplySnapshot(const LevelSnapshot& snap);
    /** @brief 現在の状態を即座にUndoスタックへ積む（追加/削除など単発で完結する変更の直前に呼ぶ） */
    void RecordUndoSnapshotNow();
    /** @brief ドラッグ/テキスト編集の開始時に変更前を仮記録する、IsItemActivated() の直後に呼ぶ */
    void BeginUndoCapture();
    /** @brief BeginUndoCapture()後、実際に値が変わったことを記録する（変更が無ければCommit時に捨てられる） */
    void MarkUndoDirty();
    /** @brief ドラッグ/テキスト編集の終了時に呼ぶ、実際に変化していた場合だけ Undo スタックへ確定する */
    void CommitUndoCapture();
    /**
     * @brief 直前の ImGui の項目の操作に合わせて Undo の記録を始める・変更を記録する・確定する
     * @param changed その項目で値が変わったか
     * @return changed をそのまま返す（ImGui の呼び出しを包んで使えるように）
     */
    bool CaptureItemUndo(bool changed);
    /** @brief Undoスタックから1つ前の状態へ戻す（Ctrl+Z） */
    void Undo();
    /** @brief Redoスタックから1つ先の状態へ進める（Ctrl+Y） */
    void Redo();

    /** @brief 選択中のオブジェクト/トリガーを削除する（削除ボタンとDeleteキー共用） */
    void DeleteSelected();
    /** @brief 選択中のオブジェクト/トリガーを複製して選択を移す（複製ボタンとCtrl+D共用） */
    void DuplicateSelected();
    /** @brief 選択中の配置物をエディタ内クリップボードへコピーする */
    void CopySelected();
    /** @brief エディタ内クリップボードの配置物を複製して貼り付ける */
    void PasteClipboard();

    /**
     * @brief 選択対象の種類ごとの編集操作（配置物・トリガー・外部実体で振る舞いを切り替えるStrategy）
     * @note 既定実装は何もしない（未選択を表す）、indexが範囲外なら各派生も何もしない
     */
    class ISelectionKind {
    public:
        /** @brief 派生クラスを基底クラスから正しく破棄できるようにする仮想デストラクタ */
        virtual ~ISelectionKind() = default;
        /** @brief 対象のワールド位置を返す（位置を持たなければfalse） */
        virtual bool WorldPosition(const StageEditor&, int, Vector3&) const {
            return false;
        }
        /** @brief 画面座標で置かれていて3D空間上の位置を持たないか */
        virtual bool IsScreenAnchor(const StageEditor&, int) const {
            return false;
        }
        /** @brief Shift+ドラッグの基準にする現在のZ（親からの相対値） */
        virtual float LocalZ(const StageEditor&, int) const {
            return 0.0f;
        }
        /** @brief Shift+ドラッグでZを書き換える */
        virtual void SetLocalZ(StageEditor&, int, float, bool) const { }
        /**
         * @brief 3Dビューのドラッグでワールド位置を追従させる
         * @param axis 0=XY 1=Xのみ 2=Yのみ
         */
        virtual void DragTo(StageEditor&, int, float, float, int, bool) const { }
        /** @brief 矢印キーで少しずつ動かす */
        virtual void Nudge(StageEditor&, int, const Vector3&) const { }
        /** @brief 削除する（削除したらtrue） */
        virtual bool Delete(StageEditor&, int) const {
            return false;
        }
        /** @brief 複製して選択を移す */
        virtual void Duplicate(StageEditor&, int) const { }
        /**
         * @brief 3Dビューでクリックした対象を選択状態にする
         * @param additive Ctrl押下中なら既存の選択に加える
         */
        virtual void SelectFromClick(StageEditor&, int, bool) const { }
        /** @brief 右クリックした対象を選択状態にする */
        virtual void SelectFromContext(StageEditor&, int) const { }
        /** @brief 右クリックメニューの中身を描く（描いたらtrue、falseなら配置メニューを出す） */
        virtual bool DrawContextMenu(StageEditor&, int) const {
            return false;
        }
        /** @brief 詳細パネルを描く（描いたらtrue） */
        virtual bool DrawInspector(StageEditor&) const {
            return false;
        }
        /** @brief イベント接続の発生元として使う番号（使えなければ-1） */
        virtual int EventSourceIndex(const StageEditor&, int) const {
            return -1;
        }

    protected:
        /** @brief この選択種別が扱う対象の数（番号が有効かの判定に使う） */
        virtual int Count(const StageEditor&) const {
            return 0;
        }
        /** @brief 番号が有効な対象を指しているかを返す */
        bool IsValid(const StageEditor& editor, int index) const {
            return index >= 0 && index < Count(editor);
        }
        /** @brief 番号が有効なら、元に戻せるよう今の状態を記録して true を返す（編集を始める前の確認） */
        bool BeginEdit(StageEditor& editor, int index) const {
            if (!IsValid(editor, index)) {
                return false;
            }
            editor.RecordUndoSnapshotNow();
            return true;
        }
        /** @brief ドラッグなどで実際に動かした時だけ、元に戻す記録が必要だと印を付ける */
        void MarkUndoIfMoved(StageEditor& editor, bool moved) const {
            if (moved) {
                editor.MarkUndoDirty();
            }
        }
    };
    class ObjectSelectionKind;
    class TriggerSelectionKind;
    class ExternalSelectionKind;
    /** @brief 選択種別に対応する操作を取得する */
    static const ISelectionKind& SelectionKindOf(SelKind kind);
    /** @brief 指定位置からテストを始め、プレイヤー未登録なら警告を出す */
    void StartPlayTestOrWarn(const Vector3& worldPosition);

    /** @brief スナップ有効時、値をスナップ間隔の倍数へ丸める（無効時はそのまま返す） */
    float SnapValue(float v) const;

    std::vector<ObjectDesc> objectClipboard_;
    LevelSnapshot lastSavedSnapshot_;
    EditorHistory<LevelSnapshot> history_;

    bool dirty_ = false; // 最後の保存以降に編集があるか（未保存マーカーと開く時の破棄確認に使う）

    char hierarchySearch_[textBufferCapacity::kIdentifier] = { };
    int hierarchyKindFilter_ = 0; ///< 配置物一覧を種類で絞り込む番号（0 はすべて、表は StageEditorPanels.cpp）

    editor::StageEditorSnap snap_; ///< スナップの設定と計算

    /** @brief アセットパレットでクリックした時の動作 */
    enum class PaletteMode { kPlaceNew, kReplaceSelection };
    PaletteMode paletteMode_ = PaletteMode::kPlaceNew;
    /** @brief Resourcesから見つかった素材の表示情報 */
    using DiscoveredAsset = stageEditor::DiscoveredAsset;
    std::vector<DiscoveredAsset> discoveredAssets_;
    bool assetsScanned_ = false; // 素材一覧を作ったか（以後は一覧を更新ボタンでだけ作り直す）
    char paletteSearch_[textBufferCapacity::kName] = {}; // 素材名の検索語
    engine::graphics::ModelThumbnailBaker thumbnailBaker_; // 素材パレットの縮小画像を1フレームに1件ずつ作る
    std::vector<stageEditor::LevelTemplateEntry> levelTemplates_; // お手本のステージの一覧（一覧を開いた時にフォルダを読み直す）
    std::vector<stageEditor::RoomShelfEntry> roomShelf_; // 部屋のひな形の一覧（保存した時と更新を押した時に読み直す）
    bool roomShelfLoaded_ = false; // 部屋のひな形の一覧を一度でも読んだか（初めて棚を開いた時に読む）

    // ── ビューのドラッグ操作（掴んだ後はマウスがビューの外へ出ても続け、どこで離しても確定する）──
    /** @brief ドラッグ開始時の対象1件ぶんの値（移動量・回転量・拡縮量はここからの累積で求める） */
    using DragStartTransform = stageEditor::DragStartTransform;
    /** @brief 左ボタンのドラッグ（配置物・範囲選択・画面UIの印）の途中か */
    bool IsViewportDragActive() const {
        return viewDrag_.viewportDragging || viewDrag_.boxSelecting || viewDrag_.uiDragLayout != nullptr;
    }
    /**
     * @brief ドラッグ中の処理を1フレーム進める（ボタンが離れていれば確定する）
     * @return ドラッグ中だったならtrue（このフレームは新しい操作を受け付けない）
     */
    bool UpdateActiveViewportDrag(float mouseX, float mouseY);
    /** @brief ドラッグ・範囲選択を確定して状態を戻す */
    void FinishViewportDrag(float mouseX, float mouseY);
    /** @brief ドラッグに関わる状態をすべて戻す */
    void ResetViewportDragState();
    /** @brief ドラッグ開始時のマウス位置と選択物の値を控える */
    void CaptureDragStart(float mouseX, float mouseY);
    /** @brief マウス直下のハンドル・印・配置物を調べてカーソルを決める */
    void UpdateViewportHover(float mouseX, float mouseY);
    /** @brief マウス直下の情報を消す */
    void ClearViewportHover();
    /**
     * @brief ハンドルの軸の画面上の向きに沿ったマウス移動量を返す
     * @param axis 1: X / 2: Y / 3: Z
     * @param deltaX,deltaY マウスの移動量
     * @return 矢印の向きへ動かすと正になるピクセル数
     */
    float AxisDragPixels(int axis, float deltaX, float deltaY) const;
    /** @brief 画面UIの印のドラッグを始める */
    void BeginUILayoutDrag(UILayout* layout, size_t index, float mouseX, float mouseY);
    /** @brief 画面UIの印をマウスへ追従させる（Ctrlで格子に揃え、Shiftで動きの大きい軸だけ動かす） */
    void UpdateUILayoutDrag(float mouseX, float mouseY);
    /**
     * @brief 選択中の画面UIの印を矢印キーで動かす
     * @param dirX,dirY 動かす向き（上が正）
     * @return 印を動かしたならtrue（配置物を選択中や、印を選択していない時はfalse）
     */
    bool NudgeSelectedUILayoutHandle(float dirX, float dirY);
    /** @brief 画面UIの印とパネルの表示を切り替える（Uキー） */
    void ToggleUILayoutEditing();
    /** @brief ドラッグ中の移動量や数値をカーソルの近くに出す */
    void DrawDragReadout();
    /** @brief 左右のパネルとゲームビューの境目に、幅を変えるつまみを出す */
    void RenderPanelSplitters();

    /** @brief ビューの上でドラッグしている間とマウスを重ねている間だけ使う状態（掴んだ時の値・回転の累積・マウス直下のハンドル） */
    using ViewDragState = stageEditor::ViewDragState;
    ViewDragState viewDrag_;

    static inline float sLeftPanelWidth = kLeftPanelWidth; // 左の列の幅（シーンをまたいで保つ）
    static inline float sRightPanelWidth = kRightPanelWidth; // 右の列の幅

    // クリックした瞬間にオブジェクト原点へ位置が飛ばないよう、掴んだ時の
    // (オブジェクト位置 - マウスの接地位置)のオフセットを保持し、ドラッグ中はこれを保ったまま追従させる
    int parentLinkChildIndex_ = -1; // マウス親子リンクで親のクリックを待っている子

    /** @brief 配置物の設定と親子やイベントの参照を調べ、問題の説明を issues の後ろへ足す */
    void ValidateObjects(std::vector<std::string>& issues) const;
    /** @brief トリガーの名前とフラグ名と半径を調べ、問題の説明を issues の後ろへ足す */
    void ValidateTriggers(std::vector<std::string>& issues) const;
    /** @brief グラフの紐付けと空の画像のファイルが実在するかを調べ、問題の説明を issues の後ろへ足す */
    void ValidateReferencedFiles(std::vector<std::string>& issues) const;
    /** @brief 保存前検証を実行し修正が必要な項目を返す */
    std::vector<std::string> ValidateLevel() const;
    /** @brief 未保存内容を一定間隔で復旧用ファイルへ退避する */
    void UpdateAutoSave(float realDt);
    /** @brief 選択中の配置物を名前付きプレハブへ保存する */
    void SaveSelectedPrefab();
    /** @brief 名前付きプレハブを画面中央へ生成する */
    void InstantiatePrefab();

    float autoSaveElapsed_ = 0.0f;
    static constexpr float kAutoSaveIntervalSeconds = 30.0f;
    bool autoSaveEnabled_ = true;
    bool recoveryAvailable_ = false;
    std::string recoveryPath_;
    std::vector<std::string> validationIssues_;
    char prefabName_[textBufferCapacity::kIdentifier] = "stage_part";
    StageEditorEventConnection eventConnection_;
    int validationFocusIndex_ = -1;
    char waveGroupName_[textBufferCapacity::kIdentifier] = "wave_1";
    int waveEnemyType_ = 0;
    int waveEnemyCount_ = 3;
    float waveSpacing_ = 2.0f;
    int waveStartTrigger_ = -1;
    bool showStageAnalysis_ = false;
    bool showSavedDiff_ = false;
    bool showEditorHelp_ = false;
    bool showFlagsPanel_ = false;
    bool showWorkflowPanel_ = false;
    bool showNoCodeEventPanel_ = false;
    bool showGraphPanel_ = false;
    bool showLevelPanel_ = false;
    /** @brief 選択位置かビュー中央から遊ぶ */
    void PlayFromHere();
    /** @brief 素材や設定のドラッグ元を表示する */
    void RenderPlacementPresets(bool popup);
    /** @brief 部品をビューへ運ぶ操作を開始する */
    void PlacementSource(const char* label, const ObjectDesc& desc);
    /** @brief ゲーム画像に落とした部品を追加する */
    void AcceptPlacementDrop();
    /** @brief 配置物を追加して履歴と選択を更新する */
    void PlacePart(const ObjectDesc& part, const Vector3& position, bool activateOnFlag = false);
    /** @brief 選択物を真下の床に下ろす */
    void DropSelectionToFloor();
    /** @brief 新規配置の設定に合わせて床に乗せる */
    void SettleNewObject(ObjectDesc& desc) const;
    /** @brief 部品の組み合わせを保って床に乗せる高さの差を返す */
    float GroupFloorShift(const std::vector<ObjectDesc>& parts) const;
    /** @brief 当たり判定から床に乗る中心の高さを求める */
    float FloorPositionY(const ObjectDesc& desc, const Vector3& world, const std::vector<engine::AABB>& floors) const;
    /** @brief 設定した角度へ回転を丸める */
    float SnapRotation(float radians, bool temporary = false) const;
    static constexpr float kDefaultAngleDegrees = 15.0f; ///< 回転の吸着の既定の刻み（度）
    float angleStepDegrees_ = kDefaultAngleDegrees; ///< 回転の吸着の刻み（度）
    Vector3 rotationInput_ = {}; ///< 角度を丸める前の入力値
    int rotationInputIndex_ = -1; ///< 回転を入力中の配置物
    bool angleSnap_ = false; ///< 回転を刻みにそろえるか
    bool autoFloor_ = true; ///< 新しく置く物を床の上に乗せるか
    ObjectDesc draggedPart_; ///< 棚からビューへ運んでいる最中の部品
    bool showGrid_ = true; // スナップON時にグリッド線を描くか
    int levelFileIndex_ = -1; // レベル切替コンボの選択位置（-1は未選択）
    char newLevelName_[textBufferCapacity::kIdentifier] = "level03";
    std::string openPathInput_; ///< 開くレベルのパスの入力欄（入力しただけでは保存先は変わらない）
    std::string pendingOpenPath_; ///< 未保存の確認の後に開くレベルのパス
    std::string pendingNewLevelPath_; ///< 未保存の確認の後に作る新しいレベルのパス
    char templateGuideText_[textBufferCapacity::kLabel] = "案内文をここに";
    char templateDoorCondition_[textBufferCapacity::kName] = "condition_room_clear";
    bool showWavePanel_ = false;
    bool showEnemyTypeEditor_ = false; ///< 「敵を作る」画面を開いているか
    EnemyTypeEditor enemyTypeEditor_; ///< 「敵を作る」画面
    char graphPathBuffer_[textBufferCapacity::kRelativePath] = { };
    char commentBuffer_[textBufferCapacity::kParagraph] = { }; ///< 説明書きの入力欄（comment_ の写し）
    char newFlagGraphFlag_[textBufferCapacity::kIdentifier] = { };
    char newFlagGraphPath_[textBufferCapacity::kRelativePath] = "Resources/Graphs/";
    /** @brief 使い方パネルの制作チェックリストの項目数（項目の文言は StageEditorWorkflowPanels.cpp の表） */
    static constexpr int kHelpChecklistCount = 5;
    bool helpChecklist_[kHelpChecklistCount] = { };
#endif
