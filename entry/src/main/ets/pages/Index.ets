import { common } from '@kit.AbilityKit';
import { window } from '@kit.ArkUI';
import { preferences } from '@kit.ArkData';
import { privacyManager } from '@kit.AppGalleryKit';
import { util } from '@kit.ArkTS';
import receiver, { ReceiverStatus, ReceiverView } from 'libqiscreen.so';

interface DisplayPreset {
  label: string;
  width: number;
  height: number;
}

// Keep the order stable because the index is stored in preferences.
const DISPLAY_PRESETS: DisplayPreset[] = [
  { label: '1080p', width: 1920, height: 1080 },
  { label: '720p', width: 1280, height: 720 },
  { label: '2K', width: 2560, height: 1440 },
  { label: '4K', width: 3840, height: 2160 }
];
const DISPLAY_ORDER: number[] = [3, 2, 0, 1];
const FRAME_RATES: number[] = [30, 60];

// Light HarmonyOS-style palette for the home screen.
const BACKGROUND: string = '#F1F5FA';
const PANEL: string = '#FFFFFF';
const INSET: string = '#F4F6F9';
const LINE: string = '#DDE5F0';
const INK: string = '#182431';
const MUTED: string = '#52667D';
const ACCENT: string = '#1459D9';
const ACCENT_SOFT: string = '#E8EFFE';
const ON_ACCENT: string = '#FFFFFF';
const WARNING: string = '#B83D28';
const ONLINE: string = '#00795D';
const PANEL_SHADOW: ShadowOptions = { radius: 28, color: '#0D0A1F44', offsetX: 0, offsetY: 6 };
// Dark glass palette for controls floating over the streamed desktop.
const GLASS: string = '#F2151F30';
const GLASS_ACTIVE: string = '#33FFFFFF';
const GLASS_INK: string = '#FFFFFF';
const GLASS_MUTED: string = '#A8B0BC';
const GLASS_ACCENT: string = '#6EA8FF';

@Entry
@Component
struct Index {
  @State private deviceName: string = '栖屏';
  @State private listening: boolean = false;
  @State private streaming: boolean = false;
  @State private ready: boolean = false;
  @State private settingsLoaded: boolean = false;
  @State private busy: boolean = false;
  @State private showControls: boolean = true;
  @State private showDiagnostics: boolean = false;
  @State private showSettings: boolean = false;
  @State private layoutWidth: number = 380;
  @State private layoutHeight: number = 800;
  @State private nativeError: string = '';
  @State private actionError: string = '';
  @State private settingsError: string = '';
  @State private quality: number = 0;
  @State private fpsIndex: number = 1;
  @State private lowLatency: boolean = true;
  @State private streamWidth: number = 1920;
  @State private streamHeight: number = 1080;
  @State private client: string = '';
  @State private sourceAgeP95: number = -1;
  @State private audioFrames: number = 0;
  @State private showHelp: boolean = false;
  @State private connecting: boolean = false;
  @State private firstFrameMs: number = -1;
  @State private decodeP95: number = -1;
  @State private skippedFrames: number = 0;
  @State private queuedFrames: number = 0;
  @State private nameHint: string = '';
  private pageVisible: boolean = true;
  private saveQueue: Promise<void> = Promise.resolve();
  @State private showLicenses: boolean = false;
  @State private licenseText: string = '';
  @State private highQuality: boolean = false;
  @State private legacyPairing: boolean = false;
  @State private refreshing: boolean = false;
  private refreshTimeout: number = -1;
  @State private viewScale: number = 1;
  @State private viewPanX: number = 0;
  @State private viewPanY: number = 0;
  @State private videoCodec: string = 'H.264';
  @State private receiveFps: number = 0;
  @State private renderFps: number = 0;
  @State private bitrate: number = 0;
  @State private resolutionNote: string = '';
  private rateTime: number = 0;
  private rateReceived: number = 0;
  private rateShown: number = 0;
  private rateBytes: number = 0;
  private timer: number = -1;
  private pageActive: boolean = false;
  private windowUpdateSequence: number = 0;
  private windowUpdate: Promise<void> = Promise.resolve();
  private lastTouchVersion: number = 0;
  private controller: XComponentController = new XComponentController();
  private prefs?: preferences.Preferences;

  aboutToAppear(): void {
    this.pageActive = true;
    this.lastTouchVersion = receiver.viewStatus().touchVersion;
    receiver.setStateCallback((viewOnly: boolean) => {
      if (viewOnly) {
        this.refreshView();
      } else {
        this.refresh();
      }
    });
    this.loadSettings();
    this.refresh();
    this.updateWindow(this.listening || this.streaming);
  }
  onPageShow(): void {
    this.pageVisible = true;
    this.refresh();
  }
  onPageHide(): void {
    this.pageVisible = false;
    this.stopTimer();
  }
  private stopTimer(): void {
    if (this.timer >= 0) clearInterval(this.timer);
    this.timer = -1;
  }
  aboutToDisappear(): void {
    console.info('QiScreen page disappearing');
    this.pageActive = false;
    receiver.setStateCallback(null);
    this.clearRefreshHint();
    this.stopTimer();
    receiver.stop().catch(() => {});
    this.updateWindow(false);
  }
  onBackPress(): boolean {
    if (this.showLicenses) { this.showLicenses = false; return true; }
    if (this.showHelp) { this.showHelp = false; return true; }
    if (this.showSettings) { this.closeSettings(); return true; }
    if (this.streaming && this.showDiagnostics) { this.showDiagnostics = false; return true; }
    if (this.streaming && this.viewScale > 1) { receiver.setZoom(1); return true; }
    if (this.streaming || this.listening) { this.toggleReceiver(); return true; }
    return false;
  }
  private async loadSettings(): Promise<void> {
    try {
      const context = this.getUIContext().getHostContext() as common.UIAbilityContext;
      this.prefs = await preferences.getPreferences(context, { name: 'qiscreen' });
      const values = await this.prefs.getAll() as Record<string, preferences.ValueType>;
      const name = values['name'];
      const quality = values['quality'];
      const fps = values['fps'];
      const lowLatency = values['lowLatency'];
      const highQuality = values['highQuality'];
      if (!this.pageActive) return;
      this.deviceName = typeof name === 'string' ? name.trim().slice(0, 20) || '栖屏' : '栖屏';
      this.nameHint = this.validateName(this.deviceName);
      this.quality = typeof quality === 'number' && Number.isInteger(quality) && DISPLAY_PRESETS[quality] ? quality : 0;
      this.fpsIndex = fps === 0 ? 0 : 1;
      this.highQuality = highQuality === true;
      this.legacyPairing = values['legacyPairing'] === true;
      receiver.setLowLatency(lowLatency !== false);
      this.refresh();
    } catch (e) { this.settingsError = '无法读取接收设置，已使用默认值。'; }
    finally { this.settingsLoaded = true; }
  }
  private refresh(): void {
    if (!this.pageActive) return;
    const state: ReceiverStatus = receiver.status();
    const wasStreaming = this.streaming;
    const wasListening = this.listening;
    this.ready = state.ready;
    this.listening = state.listening;
    this.streaming = state.streaming;
    this.connecting = state.connecting;
    if (this.refreshing && (!this.listening || this.streaming || this.connecting)) this.clearRefreshHint();
    if (this.streaming && this.pageVisible) {
      if (this.timer < 0) this.timer = setInterval(() => this.refresh(), 1000);
    } else {
      this.stopTimer();
    }
    this.firstFrameMs = state.firstFrameMs;
    this.decodeP95 = state.decodeP95Ms;
    this.skippedFrames = state.skippedFrames;
    this.queuedFrames = state.queuedFrames;
    this.streamWidth = state.width;
    this.streamHeight = state.height;
    this.client = state.client;
    this.lowLatency = state.lowLatency;
    this.sourceAgeP95 = state.sourceAgeP95Ms;
    this.audioFrames = state.audioFrames;
    this.applyView(state);
    this.videoCodec = state.videoCodec;
    this.resolutionNote = state.height < state.requestedHeight ? 'Mac 当前发送的分辨率低于所选目标' : '';
    const now: number = Date.now();
    if (!wasStreaming || !this.streaming || now < this.rateTime || state.receivedFrames < this.rateReceived
      || state.frames < this.rateShown || state.receivedBytes < this.rateBytes) {
      this.rateTime = now; this.rateReceived = state.receivedFrames;
      this.rateShown = state.frames; this.rateBytes = state.receivedBytes;
      this.receiveFps = 0; this.renderFps = 0; this.bitrate = 0;
    } else if (now - this.rateTime >= 900) {
      const seconds: number = (now - this.rateTime) / 1000;
      this.receiveFps = (state.receivedFrames - this.rateReceived) / seconds;
      this.renderFps = (state.frames - this.rateShown) / seconds;
      this.bitrate = (state.receivedBytes - this.rateBytes) * 8 / seconds / 1000000;
      this.rateTime = now; this.rateReceived = state.receivedFrames;
      this.rateShown = state.frames; this.rateBytes = state.receivedBytes;
    }
    const newError = state.error.length > 0 && state.error !== this.nativeError;
    this.nativeError = state.error;
    if (this.streaming && !wasStreaming) {
      this.showSettings = false;
      this.showLicenses = false;
      this.showHelp = false;
      this.showControls = this.nativeError.length > 0;
      this.showDiagnostics = this.showControls;
      console.info(`QiScreen first-frame state notification: ${state.stateNotifyMs} ms`);
    } else if (!this.streaming && wasStreaming) {
      this.showControls = true;
      this.showDiagnostics = false;
    }
    if (newError && this.streaming) {
      this.showControls = true;
      this.showDiagnostics = true;
    }
    if (wasListening !== this.listening || wasStreaming !== this.streaming) {
      this.updateWindow(this.listening || this.streaming);
    }
  }
  private refreshView(): void {
    if (this.pageActive) this.applyView(receiver.viewStatus());
  }
  private applyView(state: ReceiverView): void {
    this.viewScale = state.viewScale;
    this.viewPanX = this.getUIContext().px2vp(state.viewPanX);
    this.viewPanY = this.getUIContext().px2vp(state.viewPanY);
    const taps: number = state.touchVersion - this.lastTouchVersion;
    this.lastTouchVersion = state.touchVersion;
    if (this.streaming && taps > 0 && taps % 2 === 1) {
      this.showControls = !this.showControls;
      if (!this.showControls) this.showDiagnostics = false;
    }
  }
  private updateWindow(keepAwake: boolean): void {
    const sequence = ++this.windowUpdateSequence;
    const stream = this.pageActive && this.streaming;
    // Serialize window writes so an older transition cannot finish after the newer one.
    this.windowUpdate = this.windowUpdate.then(async () => {
      if (sequence !== this.windowUpdateSequence) return;
      try {
        const context = this.getUIContext().getHostContext() as common.UIAbilityContext;
        const mainWindow = await window.getLastWindow(context);
        if (sequence !== this.windowUpdateSequence) return;
        await mainWindow.setWindowKeepScreenOn(keepAwake);
        if (sequence !== this.windowUpdateSequence) return;
        await mainWindow.setPreferredOrientation(stream ? window.Orientation.AUTO_ROTATION_LANDSCAPE
          : window.Orientation.AUTO_ROTATION);
        if (sequence !== this.windowUpdateSequence) return;
        await mainWindow.setWindowSystemBarEnable(stream ? [] : ['status', 'navigation']);
        if (!stream) {
          if (sequence !== this.windowUpdateSequence) return;
          await mainWindow.setWindowSystemBarProperties({
            statusBarColor: BACKGROUND, statusBarContentColor: '#000000',
            navigationBarColor: BACKGROUND, navigationBarContentColor: '#000000'
          });
        }
      } catch (e) { console.warn('QiScreen window update could not finish'); }
    });
  }

  private changeLatencyMode(enabled: boolean): void {
    if (this.lowLatency === enabled) return;
    receiver.setLowLatency(enabled);
    this.lowLatency = enabled;
    if (this.streaming) this.saveSettings();
  }

  private validateName(value: string): string {
    if (/[.\x00-\x1F\x7F]/.test(value)) return '请去掉英文句点或控制字符';
    if (new util.TextEncoder().encodeInto(value).length > 50) return '名称过长，请缩短到 50 字节以内（约 16 个汉字）';
    return '';
  }

  private closeSettings(): void {
    this.showSettings = false;
    if (this.listening) return;
    this.deviceName = this.deviceName.trim() || '栖屏';
    this.nameHint = this.validateName(this.deviceName);
    if (!this.nameHint) {
      this.actionError = '';
      this.saveSettings();
    }
  }

  private saveSettings(): void {
    const store = this.prefs;
    if (!store) return;
    const name = this.deviceName;
    const quality = this.quality;
    const fps = this.fpsIndex;
    const highQuality = this.highQuality;
    const legacyPairing = this.legacyPairing;
    const lowLatency = this.lowLatency;
    // Keep disk writes off the start/stop path, and commit rapid changes in order.
    this.saveQueue = this.saveQueue.then(async () => {
      await store.put('name', name);
      await store.put('quality', quality);
      await store.put('fps', fps);
      await store.put('highQuality', highQuality);
      await store.put('legacyPairing', legacyPairing);
      await store.put('lowLatency', lowLatency);
      await store.flush();
      this.settingsError = '';
    }).catch(() => { this.settingsError = '无法保存接收设置，本次仍可使用。'; });
  }

  private clearRefreshHint(): void {
    if (this.refreshTimeout >= 0) clearTimeout(this.refreshTimeout);
    this.refreshTimeout = -1;
    this.refreshing = false;
  }

  private refreshDiscovery(): void {
    if (this.refreshing || this.busy || !this.listening || this.connecting) return;
    if (!receiver.refreshDiscovery()) {
      this.refresh();
      return;
    }
    this.refreshing = true;
    this.refreshTimeout = setTimeout(() => this.clearRefreshHint(), 2500);
  }

  private async toggleReceiver(): Promise<void> {
    if (this.busy || !this.settingsLoaded || (!this.listening && !this.streaming && !this.ready)) return;
    this.busy = true;
    this.actionError = '';
    this.showSettings = false;
    try {
      if (this.listening || this.streaming) {
        await receiver.stop();
        return;
      }
      this.deviceName = this.deviceName.trim().slice(0, 20) || '栖屏';
      this.nameHint = this.validateName(this.deviceName);
      if (this.nameHint) { this.showSettings = true; return; }
      const preset = DISPLAY_PRESETS[this.quality];
      const context = this.getUIContext().getHostContext() as common.UIAbilityContext;
      if (!await this.ensurePrivacyConsent(context) || !this.pageActive || !this.pageVisible) return;
      await receiver.start(this.deviceName, context.filesDir, preset.width, preset.height,
        FRAME_RATES[this.fpsIndex], this.highQuality, this.legacyPairing);
    } catch (e) { this.actionError = '操作未完成，请重试。'; }
    finally {
      this.refresh();
      this.busy = false;
    }
  }

  private async ensurePrivacyConsent(context: common.UIAbilityContext): Promise<boolean> {
    try {
      let result = privacyManager.getAppPrivacyResult().find(item =>
        item.type === privacyManager.AppPrivacyType.PRIVACY_AGREEMENT);
      if (result?.result !== privacyManager.AppPrivacyResultType.FULL_MODE_AGREED) {
        await privacyManager.requestAppPrivacyConsent(context);
        result = privacyManager.getAppPrivacyResult().find(item =>
          item.type === privacyManager.AppPrivacyType.PRIVACY_AGREEMENT);
      }
      if (result?.result === privacyManager.AppPrivacyResultType.FULL_MODE_AGREED) return true;
      this.actionError = '同意隐私政策后才可开始接收。';
    } catch (e) {
      this.actionError = '暂时无法确认隐私签署状态，请检查华为应用市场服务后重试。';
    }
    return false;
  }

  private async openPrivacyPolicy(): Promise<void> {
    let url = 'https://agreement-drcn.hispace.dbankcloud.cn/index.html?lang=zh&agreementId=2088417307855475968';
    try {
      const policy = privacyManager.getAppPrivacyMgmtInfo().privacyInfo.find(item =>
        item.type === privacyManager.AppPrivacyLinkType.PRIVACY_STATEMENT_LINK);
      if (policy?.url) url = policy.url;
    } catch (e) { console.warn('QiScreen: using published privacy policy link'); }
    try {
      const context = this.getUIContext().getHostContext() as common.UIAbilityContext;
      await context.startAbility({ action: 'ohos.want.action.viewData', uri: url });
    } catch (e) { this.actionError = '隐私政策暂时无法打开，请稍后重试。'; }
  }

  private async openLicenses(): Promise<void> {
    this.showLicenses = true;
    try {
      const context = this.getUIContext().getHostContext() as common.UIAbilityContext;
      const data = await context.resourceManager.getRawFileContent('open-source-notices.txt');
      this.licenseText = util.TextDecoder.create('utf-8').decodeToString(data);
    } catch (e) { this.licenseText = '暂时无法读取开源声明，请重新打开。'; }
  }

  private compact(): boolean {
    return this.layoutHeight < 520;
  }

  private statusText(): string {
    if (!this.settingsLoaded || (!this.ready && !this.listening)) return '正在准备';
    if (this.busy) return this.listening ? '正在停止' : '正在启动';
    if (this.nativeError || this.actionError || this.nameHint) return '需要处理';
    if (this.connecting) return '正在接入画面';
    if (this.listening) return '等待 Mac 连接';
    return '待启动';
  }

  private statusColor(): string {
    if (this.nativeError || this.actionError || this.nameHint) return WARNING;
    if (this.connecting || this.busy) return ACCENT;
    return this.listening ? ONLINE : MUTED;
  }

  private connectionTip(): string {
    if (this.connecting) return '正在接收 ' + (this.client || 'Mac') + ' 的第一帧画面';
    if (this.listening) return 'Mac 控制中心 → 屏幕镜像 → 选择本机';
    return '开启后，在 Mac「屏幕镜像」中选择本机';
  }

  private milliseconds(value: number): string {
    return value < 0 ? '—' : Math.round(value) + ' ms';
  }

  @Builder
  private SettingOption(label: string, isSelected: () => boolean, id: string, select: () => void) {
    Button(label).id(id).height(40).layoutWeight(1).padding(0).borderRadius(8)
      .fontSize(12).fontWeight(isSelected() ? FontWeight.Medium : FontWeight.Normal)
      .fontColor(isSelected() ? ON_ACCENT : MUTED).backgroundColor(isSelected() ? ACCENT : Color.Transparent)
      .accessibilitySelected(isSelected()).onClick(select);
  }

  @Builder
  private StatusPill() {
    Row({ space: 6 }) {
      if (this.connecting || this.busy) {
        LoadingProgress().width(14).height(14).color(ACCENT);
      } else {
        Circle().width(7).height(7).fill(this.statusColor());
      }
      Text(this.statusText()).fontSize(12).fontWeight(FontWeight.Medium).fontColor(this.statusColor());
    }.padding({ left: 10, right: 10, top: 6, bottom: 6 }).borderRadius(18)
      .backgroundColor(this.listening && !this.nativeError ? '#E2F7EF' : INSET);
  }

  @Builder
  private ConnectionCard() {
    Column() {
      if (!this.compact()) {
        Image($r('app.media.hero_devices')).width('100%').aspectRatio(2.18)
          .objectFit(ImageFit.Cover).accessibilityLevel('no');
      }
      Column({ space: this.compact() ? 8 : 12 }) {
        Row() {
          Text('接收设备').fontSize(13).fontColor(MUTED);
          Blank();
          this.StatusPill();
        }.width('100%');
        Text(this.deviceName || '栖屏').id('receiverName').width('100%').fontSize(this.compact() ? 24 : 28)
          .fontWeight(FontWeight.Bold).fontColor(INK).maxLines(2).textOverflow({ overflow: TextOverflow.Ellipsis });
        Text(this.connectionTip()).width('100%').fontSize(14).lineHeight(21).fontColor(MUTED)
          .maxLines(2).textOverflow({ overflow: TextOverflow.Ellipsis });
        Button(this.busy ? '正在处理…' : (this.listening ? '停止接收'
          : (this.nameHint ? '修改设备名称' : ((this.nativeError || this.actionError) ? '重试接收' : '开始接收'))))
          .id('receiverToggle').width('100%').height(this.compact() ? 46 : 50).fontSize(17).fontWeight(FontWeight.Medium)
          .fontColor(this.listening ? ACCENT : ON_ACCENT)
          .backgroundColor(this.listening ? ACCENT_SOFT : ACCENT).borderRadius(16).margin({ top: 4 })
          .enabled(!this.busy && this.settingsLoaded && (this.ready || this.listening)).onClick(() => this.toggleReceiver());
        if (this.listening && !this.connecting) {
          Button(this.refreshing ? '正在重新广播…' : 'Mac 找不到设备？重新广播')
            .id('refreshDiscovery').width('100%').height(38).fontSize(13)
            .backgroundColor(Color.Transparent).fontColor(ACCENT).enabled(!this.refreshing && !this.busy)
            .onClick(() => this.refreshDiscovery());
        }
        if (this.actionError || this.nativeError || this.settingsError || this.nameHint) {
          Text(this.nameHint || this.actionError || this.nativeError || this.settingsError)
            .width('100%').fontSize(13).lineHeight(20).fontColor(WARNING)
            .padding(10).borderRadius(10).backgroundColor('#FDEDEA');
        }
      }.width('100%').alignItems(HorizontalAlign.Start).padding(this.compact() ? 16 : 20);
    }.width('100%').backgroundColor(PANEL).borderRadius(22).clip(true).shadow(PANEL_SHADOW);
  }

  @Builder
  private ProfileValue(title: string, detail: () => string) {
    Column({ space: 6 }) {
      Text(detail()).fontSize(17).minFontSize(12).maxFontSize(17).fontWeight(FontWeight.Bold)
        .fontColor(INK).maxLines(1).textOverflow({ overflow: TextOverflow.Ellipsis });
      Text(title).fontSize(11).fontColor(MUTED).maxLines(1);
    }.layoutWeight(1).alignItems(HorizontalAlign.Center);
  }

  @Builder
  private PreviewSettings() {
    Column({ space: 14 }) {
      Row() {
        Text('接收配置').fontSize(17).fontWeight(FontWeight.Bold).fontColor(INK);
        Blank();
        Button('设置').id('receiverSettings').height(38).fontSize(14).fontWeight(FontWeight.Medium)
          .backgroundColor(ACCENT_SOFT).fontColor(ACCENT).enabled(!this.busy && this.settingsLoaded)
          .onClick(() => {
            this.nameHint = this.validateName(this.deviceName);
            this.showSettings = true;
          });
      }.width('100%');
      Row() {
        this.ProfileValue('目标分辨率', () => DISPLAY_PRESETS[this.quality].label);
        Divider().vertical(true).height(28).color(LINE);
        this.ProfileValue('目标帧率', () => FRAME_RATES[this.fpsIndex] + ' 帧');
        Divider().vertical(true).height(28).color(LINE);
        this.ProfileValue('视频编码', () => this.highQuality ? 'H.265 可选' : 'H.264');
      }.width('100%').padding({ top: 14, bottom: 14 }).backgroundColor(INSET).borderRadius(14);
      Row() {
        Text('播放策略').fontSize(13).fontColor(MUTED);
        Blank();
        Text(this.lowLatency ? '低延迟优先' : '完整播放').fontSize(13).fontWeight(FontWeight.Medium).fontColor(INK);
      }.width('100%');
    }.width('100%').alignItems(HorizontalAlign.Start).padding(this.compact() ? 16 : 20)
      .backgroundColor(PANEL).borderRadius(22).shadow(PANEL_SHADOW);
  }

  @Builder
  private ConnectionGuide() {
    Column({ space: 14 }) {
      Text('连接步骤').fontSize(17).fontWeight(FontWeight.Bold).fontColor(INK);
      this.HelpStep('1', '连接同一局域网', 'Mac 可使用网线或 Wi-Fi，保持栖屏在前台');
      this.HelpStep('2', '在 Mac 上选择「' + (this.deviceName || '栖屏') + '」', '控制中心 → 屏幕镜像');
      this.HelpStep('3', '选择「扩展显示器」', '在「系统设置 → 显示器」中调整屏幕排列');
    }.width('100%').alignItems(HorizontalAlign.Start).padding(20)
      .backgroundColor(PANEL).borderRadius(22).shadow(PANEL_SHADOW);
  }

  @Builder
  private Home() {
    Scroll() {
      Column({ space: this.compact() ? 12 : 16 }) {
        Row({ space: 12 }) {
          Image($r('app.media.app_brand_icon')).width(40).height(40).borderRadius(11).accessibilityLevel('no');
          Column({ space: 2 }) {
            Text('栖屏').fontSize(21).fontWeight(FontWeight.Bold).fontColor(INK);
            Text('Mac 无线扩展屏').fontSize(12).fontColor(MUTED);
          }.alignItems(HorizontalAlign.Start);
          Blank();
          Button('使用说明').id('receiverHelp').height(38).fontSize(13).fontWeight(FontWeight.Medium)
            .backgroundColor(PANEL).fontColor(ACCENT).onClick(() => this.showHelp = true);
        }.width('100%');
        if (this.layoutWidth >= 650) {
          Row({ space: 16 }) {
            Column() { this.ConnectionCard(); }.layoutWeight(6);
            Column({ space: 16 }) {
              this.PreviewSettings();
              if (!this.compact()) { this.ConnectionGuide(); }
            }.layoutWeight(5);
          }.width('100%').alignItems(VerticalAlign.Top);
          if (this.compact()) { this.ConnectionGuide(); }
        } else {
          this.ConnectionCard();
          this.PreviewSettings();
          this.ConnectionGuide();
        }
        Row({ space: 12 }) {
          Button('隐私政策').id('privacyPolicy').height(44).fontSize(12)
            .backgroundColor(Color.Transparent).fontColor(MUTED).onClick(() => this.openPrivacyPolicy());
          Text('·').fontSize(12).fontColor(MUTED);
          Button('开源声明').id('openSourceNotices').height(44).fontSize(12)
            .backgroundColor(Color.Transparent).fontColor(MUTED).onClick(() => this.openLicenses());
        }.width('100%').justifyContent(FlexAlign.Center);
      }.width('100%').constraintSize({ maxWidth: 1060 })
        .padding({ left: this.layoutWidth >= 720 ? 28 : 16, right: this.layoutWidth >= 720 ? 28 : 16,
          top: this.compact() ? 10 : 20, bottom: 12 });
    }.width('100%').height('100%').backgroundColor(BACKGROUND)
      .linearGradient({ direction: GradientDirection.Bottom, colors: [['#E0EBFF', 0], [BACKGROUND, 0.46]] })
      .scrollBar(BarState.Auto).edgeEffect(EdgeEffect.Spring, { alwaysEnabled: false });
  }

  @Builder
  private HelpStep(num: string, title: string, detail: string) {
    Row({ space: 12 }) {
      Text(num).fontSize(13).fontColor(ON_ACCENT).fontWeight(FontWeight.Bold)
        .width(26).height(26).textAlign(TextAlign.Center).borderRadius(13)
        .linearGradient({ angle: 135, colors: [['#4A9BFF', 0], [ACCENT, 1]] });
      Column({ space: 4 }) {
        Text(title).fontColor(INK).fontSize(15).fontWeight(FontWeight.Medium);
        if (detail.length > 0) { Text(detail).fontColor(MUTED).fontSize(12).lineHeight(18); }
      }.alignItems(HorizontalAlign.Start).layoutWeight(1);
    }.width('100%').alignItems(VerticalAlign.Top);
  }

  @Builder
  private ReceiverSettings() {
    Column({ space: 14 }) {
      Row() {
        Text('接收设置').fontSize(17).fontWeight(FontWeight.Bold).fontColor(INK);
        Blank();
        Button('完成').id('closeReceiverSettings').height(38).fontSize(14)
          .backgroundColor(ACCENT_SOFT).fontColor(ACCENT).onClick(() => this.closeSettings());
      }.width('100%');
      Scroll() {
        Column({ space: 14 }) {
          Row() {
            Text('旧版配对').fontSize(14).fontColor(INK);
            Blank();
            Toggle({ type: ToggleType.Switch, isOn: this.legacyPairing }).id('legacyPairingToggle')
              .selectedColor(ACCENT).onChange((value: boolean) => this.legacyPairing = value);
          }.width('100%');
          Text('默认直连局域网。若 Mac 无法出画，可开启旧版配对后重试。')
            .fontSize(12).fontColor(MUTED).lineHeight(18).width('100%');
          Row() {
            Text('高效视频编码').fontSize(14).fontColor(INK);
            Blank();
            Toggle({ type: ToggleType.Switch, isOn: this.highQuality }).id('highQualityToggle')
              .selectedColor(ACCENT).onChange((value: boolean) => this.highQuality = value);
          }.width('100%');
          Text('可选 H.265，编码由 Mac 决定。4K 建议选 30 帧。')
            .fontSize(11).fontColor(MUTED);
          Text('设备名称').fontSize(13).fontColor(MUTED).fontWeight(FontWeight.Medium).width('100%');
          TextInput({ text: this.deviceName, placeholder: '设备名称' }).maxLength(20).height(44)
            .backgroundColor(INSET).fontColor(INK).placeholderColor('#9AA3B8').borderRadius(10)
            .id('nameInput').onChange((value: string) => {
              this.deviceName = value;
              this.nameHint = this.validateName(value.trim());
            });
          if (this.nameHint) { Text(this.nameHint).fontSize(12).fontColor(WARNING).width('100%'); }
          Row({ space: 10 }) {
            Text('分辨率').fontSize(13).fontColor(MUTED).width(48);
            Row({ space: 4 }) {
              ForEach(DISPLAY_ORDER, (index: number) => {
                this.SettingOption(DISPLAY_PRESETS[index].label, () => this.quality === index,
                  index === 3 ? 'quality4k' : 'quality' + index, () => this.quality = index);
              }, (index: number) => index.toString());
            }.layoutWeight(1).backgroundColor(INSET).borderRadius(11).padding(3);
          }.width('100%');
          Row({ space: 10 }) {
            Text('帧率').fontSize(13).fontColor(MUTED).width(48);
            Row({ space: 4 }) {
              this.SettingOption('60 帧', () => this.fpsIndex === 1, 'fps60', () => this.fpsIndex = 1);
              this.SettingOption('30 帧', () => this.fpsIndex === 0, 'fps30', () => this.fpsIndex = 0);
            }.layoutWeight(1).backgroundColor(INSET).borderRadius(11).padding(3);
          }.width('100%');
          Row({ space: 10 }) {
            Text('策略').fontSize(13).fontColor(MUTED).width(48);
            Row({ space: 4 }) {
              this.SettingOption('低延迟优先', () => this.lowLatency, 'latencyLow', () => this.changeLatencyMode(true));
              this.SettingOption('完整播放', () => !this.lowLatency, 'latencyComplete', () => this.changeLatencyMode(false));
            }.layoutWeight(1).backgroundColor(INSET).borderRadius(11).padding(3);
          }.width('100%');
        }.width('100%').alignItems(HorizontalAlign.Start).enabled(!this.listening && !this.busy);
      }.width('100%').constraintSize({ maxHeight: Math.max(80, Math.min(440, this.layoutHeight - 166)) })
        .scrollBar(BarState.Auto).edgeEffect(EdgeEffect.Spring, { alwaysEnabled: false });
      Text(this.listening ? '接收中，请先停止接收再修改设置。' : '请在可信的局域网使用。设置在下次接收时生效。')
        .fontSize(11).fontColor(MUTED).width('100%');
    }.id('receiverSettingsPanel').padding(18).width(Math.min(404, this.layoutWidth - 28)).backgroundColor(PANEL).borderRadius(20);
  }

  build() {
    Stack({ alignContent: Alignment.Center }) {
      XComponent({ id: 'qiscreenSurface', type: XComponentType.SURFACE, libraryname: 'qiscreen', controller: this.controller })
        .width('100%').height('100%').backgroundColor(Color.Black)
        .scale({ x: this.viewScale, y: this.viewScale })
        .translate({ x: this.viewPanX, y: this.viewPanY });

      if (!this.streaming) {
        this.Home();
      }

      if (this.streaming && this.showControls) {
        Column({ space: 8 }) {
          if (this.showDiagnostics) {
            Scroll() {
            Column({ space: 12 }) {
              Row() {
                Column({ space: 4 }) {
                  Text(this.client || 'Mac 已连接').maxLines(1).textOverflow({ overflow: TextOverflow.Ellipsis }).fontSize(14).fontWeight(FontWeight.Medium).fontColor(GLASS_INK);
                  Text(this.streamWidth + ' × ' + this.streamHeight + '  /  ' + this.videoCodec)
                    .fontSize(11).fontColor(GLASS_MUTED);
                }.alignItems(HorizontalAlign.Start).layoutWeight(1);
                Button(this.lowLatency ? '低延迟' : '完整播放').id('latencyModeToggle').height(36).fontSize(12)
                  .backgroundColor(GLASS_ACTIVE).fontColor(GLASS_ACCENT).onClick(() => this.changeLatencyMode(!this.lowLatency));
              }.width('100%');
              Row() {
                Column({ space: 4 }) {
                  Text(this.receiveFps.toFixed(0) + ' fps').fontSize(22).fontWeight(FontWeight.Medium).fontColor(GLASS_INK);
                  Text('实际接收').fontSize(10).fontColor(GLASS_MUTED);
                }.layoutWeight(1).alignItems(HorizontalAlign.Start);
                Column({ space: 4 }) {
                  Text(this.renderFps.toFixed(0) + ' fps').fontSize(22).fontWeight(FontWeight.Medium).fontColor(GLASS_INK);
                  Text('提交显示').fontSize(10).fontColor(GLASS_MUTED);
                }.layoutWeight(1).alignItems(HorizontalAlign.Start);
                Column({ space: 4 }) {
                  Text(this.bitrate.toFixed(1)).fontSize(22).fontWeight(FontWeight.Medium).fontColor(GLASS_INK);
                  Text('Mbps').fontSize(10).fontColor(GLASS_MUTED);
                }.layoutWeight(1).alignItems(HorizontalAlign.Start);
              }.id('streamRates').width('100%');
              Row() {
                Text('接收时间差 P95  ' + this.milliseconds(this.sourceAgeP95)).fontSize(11).fontColor(GLASS_MUTED);
                Blank();
                Circle().width(5).height(5).fill(this.audioFrames > 0 ? GLASS_ACCENT : '#788194');
                Text(this.audioFrames > 0 ? '音频已接收' : '无音频').fontSize(11).fontColor(GLASS_MUTED).margin({ left: 5 });
              }.width('100%');
              Row() {
                Text('连接到首帧  ' + this.milliseconds(this.firstFrameMs)).fontSize(12).fontColor(GLASS_INK);
                Blank();
                Text('解码 P95  ' + this.milliseconds(this.decodeP95)).fontSize(12).fontColor(GLASS_INK);
              }.id('streamTiming').width('100%');
              Row() {
                Text('排队 ' + this.queuedFrames + ' 帧  ·  跳过显示 ' + this.skippedFrames + ' 帧')
                  .fontSize(11).fontColor(GLASS_MUTED);
                Blank();
                Button('裁切铺满').id('cropFillView').height(34).fontSize(12)
                  .backgroundColor(GLASS_ACTIVE).fontColor(GLASS_ACCENT)
                  .onClick(() => { receiver.fillView(); this.showDiagnostics = false; });
              }.width('100%');
              Text('裁切会隐藏边缘，点「适应」恢复完整桌面。')
                .fontSize(11).fontColor(GLASS_MUTED).width('100%');
              if (this.resolutionNote.length > 0 || (this.nativeError || this.actionError).length > 0) {
                Text(this.actionError || this.nativeError || this.resolutionNote).fontSize(12).fontColor('#F4C9A2').width('100%');
              }
            }.padding(16).width('100%');
            }.width('100%').constraintSize({ maxHeight: Math.max(80, this.layoutHeight - 100) })
              .backgroundColor(GLASS).borderRadius(20).scrollBar(BarState.Auto);
          }
          Row({ space: 4 }) {
            Button('−').id('zoomOut').width(40).height(42).padding(0).fontSize(22)
              .backgroundColor(Color.Transparent).fontColor(GLASS_INK).enabled(this.viewScale > 1)
              .onClick(() => receiver.setZoom(this.viewScale / 1.25));
            Button(Math.round(this.viewScale * 100) + '%').id('zoomReset').width(this.layoutWidth < 400 ? 54 : 72).height(42).padding(0).fontSize(13)
              .backgroundColor(Color.Transparent).fontColor(GLASS_ACCENT).onClick(() => receiver.setZoom(1));
            Button('＋').id('zoomIn').width(40).height(42).padding(0).fontSize(20)
              .backgroundColor(Color.Transparent).fontColor(GLASS_INK).enabled(this.viewScale < 4)
              .onClick(() => receiver.setZoom(this.viewScale * 1.25));
            Divider().vertical(true).height(18).color('#4D5563').margin({ left: 4, right: 4 });
            Button('适应').id('fitView').layoutWeight(1).height(42).padding(0).fontSize(12)
              .backgroundColor(this.viewScale === 1 ? GLASS_ACTIVE : Color.Transparent).fontColor(GLASS_INK)
              .onClick(() => receiver.setZoom(1));
            Button('诊断').id('diagnosticsToggle').layoutWeight(1).height(42).padding(0).fontSize(12)
              .backgroundColor(this.showDiagnostics ? GLASS_ACTIVE : Color.Transparent).fontColor(GLASS_INK)
              .onClick(() => this.showDiagnostics = !this.showDiagnostics);
            Button('断开').id('disconnectReceiver').layoutWeight(1).height(42).padding(0).fontSize(12)
              .backgroundColor(Color.Transparent).fontColor('#FF8A80').enabled(!this.busy).onClick(() => this.toggleReceiver());
          }.padding({ left: 8, right: 8, top: 5, bottom: 5 }).width('100%')
            .backgroundColor(GLASS).borderRadius(26);
        }.width('94%').constraintSize({ maxWidth: 480 })
          .position({ x: '50%', y: '100%' }).markAnchor({ x: '50%', y: '100%' }).translate({ y: -24 });
      }

      if (this.showSettings && !this.streaming) {
        Stack({ alignContent: Alignment.Center }) {
          Column().width('100%').height('100%').backgroundColor('#590B182E')
            .onClick(() => this.closeSettings());
          this.ReceiverSettings();
        }.width('100%').height('100%');
      }

      if (this.showLicenses) {
        Column({ space: 12 }) {
          Row() {
            Text('开源声明').fontSize(18).fontWeight(FontWeight.Bold).fontColor(INK);
            Blank();
            Button('关闭').height(36).fontColor(ACCENT).backgroundColor(ACCENT_SOFT)
              .onClick(() => this.showLicenses = false);
          }.width('100%');
          Scroll() {
            Text(this.licenseText).fontSize(12).fontColor(INK).width('100%');
          }.layoutWeight(1).scrollBar(BarState.Auto).edgeEffect(EdgeEffect.Spring, { alwaysEnabled: false });
        }.padding({ top: 20, bottom: 20,
          left: this.layoutWidth > this.layoutHeight ? 56 : 20,
          right: this.layoutWidth > this.layoutHeight ? 56 : 20 })
          .width('100%').height('100%').backgroundColor(BACKGROUND)
          .transition(TransitionEffect.OPACITY.animation({ duration: 300, curve: Curve.EaseInOut }));
      }

      if (this.showHelp) {
        Stack({ alignContent: Alignment.Center }) {
          Column().width('100%').height('100%').backgroundColor('#66000000')
            .onClick(() => this.showHelp = false);
          Scroll() {
          Column({ space: 16 }) {
            Row() {
              Text('使用说明').fontSize(18).fontWeight(FontWeight.Bold).fontColor(INK);
              Blank();
              Text('×').fontSize(20).fontColor(MUTED)
                .width(32).height(32).textAlign(TextAlign.Center).borderRadius(16)
                .backgroundColor(INSET).onClick(() => this.showHelp = false);
            }.width('100%');
            this.HelpStep('1', '连接同一局域网', 'Mac 可用网线或 Wi-Fi，本机连接同一局域网。保持栖屏在前台，接收时屏幕会常亮。');
            this.HelpStep('2', '打开 Mac 屏幕镜像', 'Mac 控制中心 → 屏幕镜像 → 选择「' + this.deviceName + '」。');
            this.HelpStep('3', '设为扩展显示器', '在 Mac「系统设置 → 显示器」里将其设为扩展屏，并在「排列」中拖到主屏旁边挨着；也可选镜像。连接后双击画面显示或隐藏控制栏，单击不触发。双指可放大局部，放大后单指拖动，点百分比或点「适应」恢复完整桌面。');
            Text('默认等比例完整显示，屏幕比例不同时会留黑边；诊断里的裁切铺满会隐藏边缘。分辨率为请求目标，实际接收值显示在控制栏。静止桌面的实收帧率会降低，属正常情况。局部放大不增加原画面细节；投屏会经过实时压缩，画质可能低于直接播放。')
              .fontSize(11).fontColor(MUTED).lineHeight(17);
          }.padding(22).width('100%');
          }.backgroundColor(PANEL).borderRadius(20).shadow(PANEL_SHADOW)
          .width(Math.min(460, this.layoutWidth - 32))
          .constraintSize({ maxHeight: Math.max(120, this.layoutHeight - 32) }).align(Alignment.Center)
          .edgeEffect(EdgeEffect.Spring, { alwaysEnabled: false });
        }.width('100%').height('100%')
          .transition(TransitionEffect.OPACITY.animation({ duration: 180, curve: Curve.EaseInOut }));
      }
    }.width('100%').height('100%').backgroundColor(BACKGROUND).clip(true)
    .onAreaChange((_old: Area, area: Area) => {
      this.layoutWidth = Number(area.width);
      this.layoutHeight = Number(area.height);
      const ui: UIContext = this.getUIContext();
      receiver.setViewport(ui.vp2px(Number(area.width)), ui.vp2px(Number(area.height)),
        ui.vp2px(Number(area.globalPosition.x)), ui.vp2px(Number(area.globalPosition.y)));
    });
  }
}
