using System;
using System.Windows;
using System.Windows.Input;
using System.Windows.Automation;
using System.Windows.Media;
using System.Windows.Media.Imaging;
using System.Windows.Controls;
using System.Windows.Controls.Primitives;
using System.Windows.Markup;
using System.Windows.Threading;
using System.Diagnostics;
using System.IO;
using System.Reflection;
using System.Runtime.InteropServices;
using System.Collections.Generic;
using System.Windows.Interop;
using Microsoft.Win32;
[assembly:AssemblyVersion("5.59.0.0")]
[assembly:AssemblyInformationalVersion("5.59_GPT")]
[assembly:AssemblyProduct("Waterdrop")]
class PanelApp {
 [DllImport("dwmapi.dll")] static extern int DwmSetWindowAttribute(IntPtr hwnd,int attr,ref int value,int bytes);
 [DllImport("dwmapi.dll")] static extern int DwmExtendFrameIntoClientArea(IntPtr hwnd,ref Margins margins);
 [StructLayout(LayoutKind.Sequential)] struct Margins {public int left,right,top,bottom;}
 static int Attr(IntPtr hwnd,int id,int value){return DwmSetWindowAttribute(hwnd,id,ref value,4);}
 [StructLayout(LayoutKind.Sequential)] struct Accent { public int state,flags; public uint tint; public int animation; }
 [StructLayout(LayoutKind.Sequential)] struct Policy { public int attribute;public IntPtr data; public int size; }
 [DllImport("user32.dll")] static extern bool SetWindowCompositionAttribute(IntPtr hwnd,ref Policy value);
 static bool SetAcrylic(IntPtr hwnd,bool on){
  var accent=new Accent{state=on?4:0,flags=0,tint=on?0x92FFFDFDu:0u};
  Policy value=new Policy{attribute=19,size=Marshal.SizeOf(typeof(Accent))};
  value.data=Marshal.AllocHGlobal(value.size);
  try{
   Marshal.StructureToPtr(accent,value.data,false);
   return SetWindowCompositionAttribute(hwnd,ref value);
  }catch(EntryPointNotFoundException){return false;}
  finally{Marshal.FreeHGlobal(value.data);}
 }
 static bool Transparent(){
  try{return !SystemParameters.HighContrast&&Convert.ToInt32(Microsoft.Win32.Registry.GetValue(@"HKEY_CURRENT_USER\Software\Microsoft\Windows\CurrentVersion\Themes\Personalize","EnableTransparency",1))!=0;}
  catch{return !SystemParameters.HighContrast;}
 }
 readonly bool[] colorBackdrop=new bool[3];
 bool scenery{get{return colorBackdrop[v[Material]];}set{colorBackdrop[v[Material]]=value;}}
 bool textured{get{return v[Material]==Invert||v[Material]==Liquid||v[ClickRipple]==1;}}
 Brush glassWash;
 bool refreshPending;
 void ApplyMaterial(){
  if(closed||offline)return;
  IntPtr hwnd=new WindowInteropHelper(window).Handle;
  var src=HwndSource.FromHwnd(hwnd);if(src==null||src.CompositionTarget==null)return;
  src.CompositionTarget.BackgroundColor=Colors.Transparent;
  Attr(hwnd,33,2); // DWMWCP_ROUND
  Attr(hwnd,20,0); // keep contrast with the light controls
  Margins m=new Margins{left=-1,right=-1,top=-1,bottom=-1};
  bool use=v[Acrylic]==1&&Transparent();
  Attr(hwnd,38,1);
  bool glass=false;
  if(use&&DwmExtendFrameIntoClientArea(hwnd,ref m)==0){
   glass=SetAcrylic(hwnd,true);
   if(!glass)glass=Attr(hwnd,38,3)==0;
  }else SetAcrylic(hwnd,false);
  W<Border>("Glass").Background=glass?glassWash:new SolidColorBrush(Color.FromRgb(239,239,244));
  Text("GlassNote",v[Acrylic]==0?"当前使用纯色背景":glass?"使用半透明模糊背景，关闭后改用纯色":
       use?"当前系统不支持模糊效果，已使用纯色":"Windows 透明效果已关闭，当前使用纯色");
 }
 IntPtr OnComposition(IntPtr hwnd,int msg,IntPtr w,IntPtr l,ref bool handled){
  if((msg==0x31e||msg==0x31a||msg==0x1a||msg==0x2e0||msg==0x2b1)&&!refreshPending){
   refreshPending=true;
   window.Dispatcher.BeginInvoke(new Action(delegate{ApplyMaterial();ResizePreview();refreshPending=false;}));
  }
  return IntPtr.Zero;
 }
 void SetupGlass(){
  glassWash=W<Border>("Glass").Background;
  window.SourceInitialized+=delegate{
   var src=HwndSource.FromHwnd(new WindowInteropHelper(window).Handle);
   src.AddHook(OnComposition);ApplyMaterial();
  };
  window.Loaded+=delegate{ApplyMaterial();};
 }
 [DllImport("user32",CharSet=CharSet.Unicode)] static extern IntPtr FindWindow(string cls,string name);
 [DllImport("user32")] static extern uint GetWindowThreadProcessId(IntPtr w,out uint pid);
 [DllImport("user32",CharSet=CharSet.Unicode)] static extern IntPtr SendMessageTimeout(IntPtr w,uint msg,IntPtr a,IntPtr b,uint flags,uint timeout,out IntPtr result);
 [DllImport("user32.dll",EntryPoint="PostMessageW")] static extern bool PostMessage(IntPtr w,uint msg,IntPtr a,IntPtr b);
 const uint WM_CLOSE=0x0010;
 [DllImport("Waterdrop.Preview.dll",CallingConvention=CallingConvention.Cdecl,ExactSpelling=true)]
 static extern int preview([In,Out]int[] px,int w,int h,[In]int[] state,double t,double dt,double dpi,int mode);
 static Stream Asset(string name){return Assembly.GetExecutingAssembly().GetManifestResourceStream(name);}
 IntPtr owner;uint pid; Window window; bool updating=false;
 T W<T>(string n) where T:FrameworkElement {return (T)window.FindName(n);}
 void Text(string n,string t){W<TextBlock>(n).Text=t;}
 // Indices match the main process IPC and the native preview state.
 const int OpenOnLaunch=18,HotkeyEnabled=19,AlwaysOnTop=20,Acrylic=21,LoggingEnabled=36;
 const int Material=5,Invert=1,Liquid=2,Refraction=22,GlassBlur=23,NoDesktop=24,SmoothInvert=25;
 const int MotionBlur=29,ReturnSpeed=30,ClickRipple=37,RippleUnavailable=38;
 const int RippleRange=39,RippleFrequency=40,RippleAmplitude=41;
 // Separate IPC commands. The 42 preview values and wave taps stay intact.
 const int GlassStatus=42,GlassWhiteNits=43,GlassGamut=44,GlassReferenceCheck=45;
 bool compareGlass;
 int glassRoute;
 int gamut=-1,previousGamut=100;
 bool updatingGamut;
 readonly string[] glassRoutes={"指针已暂停","HDR 浮点取色","HDR 浮点 · 估算白电平","HDR 兼容取色","SDR 取色","检测中或兼容取色"};
 const int ReturnPreview=4;
 const int ManualWaves=8,TapLimit=16,TapStride=7;
 readonly int[] waveState=new int[43+TapLimit*TapStride];
 double lastTap;
 static readonly string[] Materials={"纯色","背景反色","液态玻璃"};
 readonly int[] v={1,0,1,1,0,1,1,65,1100,2400,1,54,54,1,0,0,1600,60,1,1,0,1,70,55,0,1,0,0,1,1,100,0,0,0,0,0,0,0,0,100,100,100};
 Dictionary<int,CheckBox> check=new Dictionary<int,CheckBox>();
 Dictionary<int,Slider> slide=new Dictionary<int,Slider>();
 Dictionary<int,List<RadioButton>> radios=new Dictionary<int,List<RadioButton>>();
 Stopwatch clock=new Stopwatch();
 DispatcherTimer timer=new DispatcherTimer();
 int loggingState=-1;
 long dropFrames=0,reportFrames=0;
 double reportAt=1,frameDt=0;
 StreamWriter diagnostic;
 bool renderHooked=false;
 double period=1.0/180.0;
 const double playDuration=1.55;
 int width,height;
 const int keyPixel=unchecked((int)0xffe3e3ea);
 int[] blank,glassField,bg,frame;
 WriteableBitmap bmp;
 int mode=0;
 double prev=0;
 bool hover=false,offline=false,closed=false,error=false;
 bool Connected(){
  uint actual;
  return offline||(GetWindowThreadProcessId(owner,out actual)!=0&&actual==pid);
 }
 int Call(int key,int val=-1){
  if(offline)return key==LoggingEnabled?0:val<0?v[key]:val;
  IntPtr result;
  uint timeout=key==LoggingEnabled&&val>=0?2000u:250u;
  if(!Connected()||SendMessageTimeout(owner,val<0?0x8028u:0x8029u,(IntPtr)key,(IntPtr)val,2,timeout,out result)==IntPtr.Zero)return -1;
  return result.ToInt32();
 }
 void Read(){
  for(int i=0;i<v.Length;i++){
   if((i>=26&&i<=28)||(i>=31&&i<=36))continue; // Commands and diagnostics have separate handlers.
   int r=Call(i);if(r>=0)v[i]=r;
  }
 }
 void Set(int key,int value){
  if(updating||v[key]==value)return;
  if(key>=OpenOnLaunch&&key<=Acrylic){
   int saved=Call(key,value);
   if(saved>=0)v[key]=saved;
   if(key==HotkeyEnabled){
    int registered=Call(13);
    if(registered>=0)v[13]=registered;
   }
   Text("Status",saved==-2?(value==1?"无法注册快捷键，请检查是否被占用":"无法注销快捷键"):
        saved<0?"无法保存，请检查程序文件夹的写入权限":"已自动保存");
   ShowValues();
   if(key==AlwaysOnTop)window.Topmost=v[AlwaysOnTop]==1;
   if(key==Acrylic)ApplyMaterial();
   return;
  }
  if(key==8&&value>v[9]-200){value=v[9]-200;Text("Status","速度上下限至少相差 200 px/s");}
  if(key==9&&value<v[8]+200){value=v[8]+200;Text("Status","速度上下限至少相差 200 px/s");}
  if(value==v[key]){ShowValues();return;}
  int r=Call(key,value);
  if(r<0){error=true;Text("Status","未能保存，请检查文件权限");}
  else{
   v[key]=r;
   if(key==Material)Read();
   if(key==1)v[11]=Call(11);
   if(key==0&&r!=value){error=true;Text("Status","请从托盘退出后重新打开");}
   else if(!error)Text("Status","");
  }
  ShowValues();
  if(key==Material&&r>=0)Start(0);
  else if(key==7||key==6||key==3||key==ClickRipple)Start(2);
  else if(key==10||key==2)Start(1);
  else if(mode==0)Render(0,.006);
 }
 void Toggle(int k,string name){
  CheckBox cb=W<CheckBox>(name);check[k]=cb;
  cb.Click+=delegate{Set(k,cb.IsChecked==true?1:0);};
 }
 void SliderLink(int k,string name){
  Slider s=W<Slider>(name);slide[k]=s;
  s.ValueChanged+=delegate{Set(k,(int)Math.Round(s.Value));};
  if(k==Refraction||k==GlassBlur||k==16||k==17)return;
  int effect=(k==7||(k>=RippleRange&&k<=RippleAmplitude))?2:k==ReturnSpeed?ReturnPreview:1;
  s.PreviewMouseLeftButtonUp+=delegate{Start(effect);};
  s.PreviewKeyUp+=delegate(object sender,KeyEventArgs e){
   if(e.Key==Key.Right||e.Key==Key.Left||e.Key==Key.Up||e.Key==Key.Down||e.Key==Key.Home||e.Key==Key.End||e.Key==Key.PageUp||e.Key==Key.PageDown)Start(effect);
  };
 }
 void Group(int k,string name,string[] items){
  UniformGrid grid=W<UniformGrid>(name);
  var group=radios[k]=new List<RadioButton>();
  for(int i=0;i<items.Length;i++){
   int option=i;
   var rb=new RadioButton{GroupName=name,Content=items[i]};
   AutomationProperties.SetName(rb,(k==1?"箭头大小 ":k==Material?"指针材质 ":"响应曲线 ")+items[i]);
   if(k==Material)rb.ToolTip=new[]{"深色填充和浅色描边","开启平滑边缘时在本机逐像素反色，关闭后使用系统反色","用指针下方的画面模拟折射，周围窗口的亮度和颜色影响反光，仅在本机内存处理"}[i];
   if(k==10){
    var row=new StackPanel{Orientation=Orientation.Horizontal};
    var path=new System.Windows.Shapes.Path{Stroke=Brushes.Black,StrokeThickness=1.6,
     Data=Geometry.Parse(new[]{"M0,13 C14,13 11,0 21,0","M0,13 C10,13 11,0 21,0","M0,13 C8,13 5,0 21,0"}[i]),
     VerticalAlignment=VerticalAlignment.Center,Margin=new Thickness(0,0,8,0)};
    row.Children.Add(path);row.Children.Add(new TextBlock{Text=items[i]});rb.Content=row;
    rb.ToolTip=new[]{"渐进 · 中间速度时目标拉伸约 29%，高速时才明显拉长。","自然 · 中间速度时目标拉伸 50%，两端平缓。","灵敏 · 中间速度时目标拉伸约 71%，低速时也更容易拉长。"}[i];
   }
   rb.Checked+=delegate{Set(k,option);};
   grid.Children.Add(rb);group.Add(rb);
  }
 }
 void EnablePart(string id,bool on){
  FrameworkElement p=W<FrameworkElement>(id);p.Opacity=on?1:.42;p.IsEnabled=on;
 }
 string IdleHelp(){
  if(compareGlass)return "指针尖对准左侧白角 · "+glassRoutes[glassRoute];
  if(v[0]==0)return v[ClickRipple]==1?"指针已暂停，连续点击不同位置观察水波相遇":"指针已暂停，单击此处预览点击效果";
  if(v[ClickRipple]==1&&v[RippleUnavailable]==1)return "当前桌面无法显示折射涟漪，可在此预览";
  if(v[Material]==Liquid)return v[NoDesktop]==1?"暂时无法读取桌面，已使用半透明指针":"移过明暗交界，观察水滴的反光和折射";
  if(v[Material]==Invert&&v[SmoothInvert]==1&&v[NoDesktop]==1)return "暂时无法取色，已使用浅边深色指针";
  return "";
 }
 void ShowGamut(int strength){
  gamut=strength;
  bool visible=compareGlass&&mode==0&&gamut>=0&&gamut<=100;
  W<Border>("GamutCard").Visibility=visible?Visibility.Visible:Visibility.Collapsed;
  if(!visible)return;
  updatingGamut=true;
  W<Slider>("GamutSlider").Value=gamut;
  updatingGamut=false;
  Text("GamutPercent",gamut+"%");
  W<Button>("GamutToggle").Content=gamut==0?"开启补偿":"关闭补偿";
 }
 void SetGamut(int value){
  if(updatingGamut||offline||!compareGlass||mode!=0||gamut<0||gamut>100||value==gamut)return;
  int result=Call(GlassGamut,value);
  if(result>=0&&result<=100){
   if(value==0)previousGamut=gamut;
   ShowGamut(result);
   Text("GamutHint","指针停在左侧白角，用滚轮微调。偏青调高，偏灰调低。");
  }else{
   ShowGamut(gamut);Text("GamutHint","未保存，请检查当前屏幕的 HDR 状态和程序目录写入权限。");
  }
 }
 bool AtLeftCorner(){
  var stage=W<Grid>("Stage");
  if(!hover||width<2||height<2||stage.ActualWidth<=0||stage.ActualHeight<=0)return false;
  Point p=Mouse.GetPosition(stage);
  double scale=width/(420*Math.Max(.5,PreviewDpi()));
  double x=p.X*width/stage.ActualWidth-(width*.265-v[11]*scale*.5);
  double y=p.Y*height/stage.ActualHeight-(height*.5-v[11]*scale*.5);
  return Math.Abs(x)<=9&&Math.Abs(y)<=8;
 }
 void ReadColorRoute(){
  if(!compareGlass||mode!=0||offline){
   W<TextBlock>("ColorInfo").Visibility=Visibility.Collapsed;
   ShowGamut(-1);return;
  }
  int status=Call(GlassStatus);
  if(status<0||status>=glassRoutes.Length)status=5;
  if(status!=glassRoute){glassRoute=status;Text("Help",IdleHelp());}
  int nits=status==1||status==2?Call(GlassWhiteNits):0;
  string label=nits>0?(status==2?"估算值 ":"SDR 白电平 ")+nits+" 尼特":"";
  if(status!=0&&AtLeftCorner()){
   int check=Call(GlassReferenceCheck);
   if(check==1||check==2)label+=(label.Length==0?"":"   ·   ")+(check==1?"折射前取色吻合":"折射前取色有偏差");
  }
  Text("ColorInfo",label);
  W<TextBlock>("ColorInfo").Visibility=label.Length>0?Visibility.Visible:Visibility.Collapsed;
  int next=status>=1&&status<=3?Call(GlassGamut):-1;
  if(next!=gamut)ShowGamut(next);
 }
 void BackdropStyle(){
  if(v[Material]!=Liquid)compareGlass=false;
  W<Button>("CompareColor").Visibility=v[Material]==Liquid?Visibility.Visible:Visibility.Collapsed;
  W<Button>("CompareColor").Content=compareGlass?"退出对照":"同色对照";
  W<Button>("Backdrop").ToolTip=scenery?(textured?"切换到线条背景":"切换到亚克力背景"):"切换到彩色背景";
  if(compareGlass)W<Button>("Backdrop").ToolTip="返回预览背景";
  var ink=scenery||textured?Brushes.White:Brushes.Black;
  W<TextBlock>("Speed").Foreground=ink;
  W<TextBlock>("SpeedUnit").Foreground=ink;
 }
 void ShowValues(){
  updating=true;
  foreach(var p in check)p.Value.IsChecked=v[p.Key]==1;
  foreach(var p in slide)p.Value.Value=v[p.Key];
  foreach(var p in radios)p.Value[v[p.Key]].IsChecked=true;
  Text("SizeText",(v[1]==0?"跟随系统 · ":"")+v[11]+" px");
  Text("RunText",v[0]==1?"已启用":"已暂停");
  Text("KeyHint",v[13]==1?(v[0]==1?"暂停":"恢复")+"   Ctrl + Alt + F9":"");
  Text("ShortcutNote",v[HotkeyEnabled]==1&&v[13]==0?"快捷键不可用，解除占用后请关闭再开启":"Ctrl + Alt + F9  暂停或恢复指针动效");
  Text("DebugSpeedText",v[16]+" px/s");Text("DebugRadiusText",v[17]+" px");
  if(mode==3)Text("DebugReadout","圆周预览 · "+v[16]+" px/s · 半径 "+v[17]+" px");
  Text("Help",PreviewHelp());
  W<Grid>("GlassControls").Visibility=v[Material]==Liquid?Visibility.Visible:Visibility.Collapsed;
  W<Grid>("InvertControls").Visibility=v[Material]==Invert?Visibility.Visible:Visibility.Collapsed;
  W<Grid>("SolidControls").Visibility=v[Material]==0?Visibility.Visible:Visibility.Collapsed;
  Text("RefractionText",v[Refraction]+"%");Text("BlurText",v[GlassBlur]+"%");
  BackdropStyle();
  Text("LowText",v[8]+" px/s");Text("HighText",v[9]+" px/s");
  Text("ReturnText",(v[ReturnSpeed]/100.0).ToString("0.00")+"×");
  Text("ForceText",v[7]+"%");
  Text("RippleRangeText",v[RippleRange]+"%");
  Text("RippleFrequencyText",(v[RippleFrequency]/100.0).ToString("0.00")+"×");
  Text("RippleAmplitudeText",v[RippleAmplitude]+"%");
  EnablePart("WaveControls",v[ClickRipple]==1);
  EnablePart("Movement",v[2]==1);EnablePart("Force",v[6]==1);
  updating=false;
  ShowPresets();
 }
 // Preset commands are separate from the array shared with the preview DLL.
 const int PresetState=31,SavePreset=32,ApplyPreset=33,ReplacePreset=34,ClearPreset=35;
 readonly Button[] presetButtons=new Button[3],presetMenus=new Button[3];
 readonly Border[] presetCells=new Border[3];
 int presetFlags=-1,shownMaterial=-1;
 void WirePresets(){
  var grid=W<UniformGrid>("Presets");
  for(int i=0;i<3;i++){
   int slot=i;
   var cell=presetCells[i]=new Border{CornerRadius=new CornerRadius(10),Margin=new Thickness(4,0,4,0)};
   var row=new DockPanel();
   var main=presetButtons[i]=new Button{Padding=new Thickness(0),FontSize=13};
   var more=presetMenus[i]=new Button{Content="⋯",FontSize=17,Padding=new Thickness(0),Width=28};
   var menu=new ContextMenu{PlacementTarget=cell,Placement=PlacementMode.Top};
   var replace=new MenuItem{Header="用当前设置覆盖"};
   var clear=new MenuItem{Header="清空预设",Tag="Clear"};
   if(!SystemParameters.HighContrast){
    menu.Style=(Style)window.FindResource("PresetMenu");
    replace.Style=clear.Style=(Style)window.FindResource("PresetAction");
    // Align the visible edge with the slot, leaving the shadow outside.
    menu.Placement=PlacementMode.Custom;
    menu.CustomPopupPlacementCallback=delegate(Size popup,Size target,Point offset){
     double dpi=PreviewDpi();
     double x=target.Width-popup.Width+10*dpi;
     return new[]{
      new CustomPopupPlacement(new Point(x,4*dpi-popup.Height),PopupPrimaryAxis.Horizontal),
      new CustomPopupPlacement(new Point(x,target.Height-4*dpi),PopupPrimaryAxis.Horizontal)
     };
    };
   }
   replace.Click+=delegate{ChangePreset(slot,ReplacePreset);};
   clear.Click+=delegate{ChangePreset(slot,ClearPreset);};
   menu.Items.Add(replace);menu.Items.Add(clear);
   cell.ContextMenu=menu;
   ContextMenuService.SetPlacement(cell,menu.Placement);
   more.Click+=delegate{menu.IsOpen=true;};
   main.Click+=delegate{
    ChangePreset(slot,(presetFlags&(1<<slot))==0?SavePreset:ApplyPreset);
   };
   DockPanel.SetDock(more,Dock.Right);row.Children.Add(more);row.Children.Add(main);
   cell.Child=row;grid.Children.Add(cell);
  }
 }
 void ShowPresets(){
  int flags=offline?0:Call(PresetState);
  if(flags==presetFlags&&shownMaterial==v[Material])return;
  presetFlags=flags;shownMaterial=v[Material];
  for(int i=0;i<3;i++){
   bool filled=flags>=0&&(flags&(1<<i))!=0;
   bool match=filled&&(flags&(8<<i))!=0;
   bool broken=filled&&(flags&(64<<i))!=0;
   string name="预设 "+(i+1);
   var cell=presetCells[i];var main=presetButtons[i];var more=presetMenus[i];
   cell.Background=match?Brushes.Black:new SolidColorBrush(Color.FromArgb(filled?(byte)25:(byte)13,22,20,39));
   main.Foreground=more.Foreground=match?Brushes.White:Brushes.Black;
   main.FontWeight=match?FontWeights.SemiBold:FontWeights.Normal;
   main.Content=filled?name:"＋ 保存 "+(i+1);
   main.IsEnabled=flags>=0&&!broken;
   more.Visibility=filled?Visibility.Visible:Visibility.Collapsed;
   ContextMenuService.SetIsEnabled(cell,filled);
   string action=broken?"数据不完整，请覆盖或清空":match?"已应用":filled?"点击应用":"保存当前设置";
   cell.ToolTip=flags<0?"暂时无法读取预设":Materials[shownMaterial]+" · "+name+" · "+action;
   more.ToolTip="管理"+name;
   AutomationProperties.SetName(main,name+"，"+action);
   AutomationProperties.SetName(more,"管理"+name);
  }
 }
 void ChangePreset(int slot,int action){
  int material=v[Material];
  string name=Materials[material]+" · 预设 "+(slot+1);
  if(action==ReplacePreset||action==ClearPreset){
   string question=action==ClearPreset?"清空这个预设？当前设置会保留。":"用当前设置覆盖这个预设？";
   if(MessageBox.Show(window,question,name,MessageBoxButton.YesNo,MessageBoxImage.Question,MessageBoxResult.No)!=MessageBoxResult.Yes)return;
  }
  int result=Call(action,material*3+slot);
  if(result<0){
   Text("Status","预设操作失败，请检查配置文件和写入权限");
   ShowPresets();return;
  }
  if(action==ApplyPreset){
   Read();ShowValues();Start(0);
  }else ShowPresets();
  error=false;
  Text("Status",name+(action==ClearPreset?" 已清空":action==ApplyPreset?" 已应用":" 已保存"));
 }
 void Reset(){
  int[] defaults={1,0,1,1,0,0,1,65,1100,2400,1};
  error=false;
  // Allow a 1100 px/s lower bound even when the old upper bound was very low.
  if(v[9]<1300)Set(9,2400);
  for(int j=1;j<defaults.Length;j++)if(j!=Material)Set(j,defaults[j]);
  Set(15,0);Set(16,1600);Set(17,60);Set(ReturnSpeed,100);Set(ClickRipple,0);
  Set(RippleRange,100);Set(RippleFrequency,100);Set(RippleAmplitude,100);
  if(v[Material]==Invert)Set(SmoothInvert,1);
  else if(v[Material]==Liquid){Set(Refraction,70);Set(GlassBlur,55);}
  else Set(MotionBlur,1);
  if(!error)Text("Status",Materials[v[Material]]+" · 已恢复默认并保存");
  Start(1);
 }
 // Match the displayed physical pixels, including the layout transform on
 // small screens. The cursor already has subpixel coverage from the renderer.
 void ResizePreview(){
  if(closed)return;
  int w=525,h=808;
  if(!offline){
   var stage=W<Grid>("Stage");
   if(!stage.IsLoaded||PresentationSource.FromVisual(stage)==null)return;
   Point topLeft=stage.PointToScreen(new Point(0,0));
   Point bottomRight=stage.PointToScreen(new Point(stage.ActualWidth,stage.ActualHeight));
   w=(int)Math.Round(bottomRight.X-topLeft.X);h=(int)Math.Round(bottomRight.Y-topLeft.Y);
  }
  if(w<2||h<2||(w==width&&h==height))return;
  width=w;height=h;
  blank=new int[w*h];bg=new int[w*h];frame=new int[w*h];glassField=null;
  for(int i=0;i<blank.Length;i++)blank[i]=keyPixel;
  var b=new BitmapImage();
  using(Stream s=Asset("field.jpg")){
   b.BeginInit();b.CacheOption=BitmapCacheOption.OnLoad;b.StreamSource=s;b.EndInit();b.Freeze();
  }
  var target=new RenderTargetBitmap(width,height,96,96,PixelFormats.Pbgra32);
  var dv=new DrawingVisual();
  using(DrawingContext dc=dv.RenderOpen()){dc.DrawImage(b,new Rect(0,0,width,height));}
  target.Render(dv);target.CopyPixels(bg,width*4,0);
  bmp=new WriteableBitmap(width,height,96,96,PixelFormats.Bgra32,null);
  W<Image>("Artwork").Source=bmp;
  Start(mode==ManualWaves?0:mode);
 }
 // Fine contrasting curves make displacement readable even at small cursor sizes.
 int[] GlassField(){
  if(glassField!=null)return glassField;
  glassField=(int[])bg.Clone();
  for(int x=0;x<width;x++){
   double u=x/(double)width;
   double mid=height*(.56-.22*(u-.28)+.056*Math.Sin(6.2*(u-.28)));
   for(int y=0;y<height;y++){
    double row=(y-mid)/((13+6*u)*width/525.0);
    double dist=Math.Abs(row-Math.Round(row));
    double intensity=Math.Max(0,1-Math.Abs(row)/15);
    if(dist>.09||intensity==0)continue;
    int k=y*width+x,c=glassField[k];
    int ink=((int)Math.Round(row)&1)==0?0xffffff:0x12265c;
    double a=Math.Min(1,(.09-dist)*24)*intensity*.77;
    int pixel=unchecked((int)0xff000000);
    for(int b=0;b<24;b+=8)pixel|=(int)(((c>>b)&255)*(1-a)+((ink>>b)&255)*a+.5)<<b;
    glassField[k]=pixel;
   }
  }
  return glassField;
 }
 double PreviewDpi(){
  PresentationSource source=PresentationSource.FromVisual(window);
  return source!=null&&source.CompositionTarget!=null?source.CompositionTarget.TransformToDevice.M11:1.25;
 }
 // Keep one clock for successive clicks in the paused preview. Store the
 // size and wave settings with each tap, just like the desktop worker.
 void TapPreview(Point p,Grid stage){
  if(width<2||height<2||stage.ActualWidth<=0||stage.ActualHeight<=0)return;
  bool begin=mode!=ManualWaves;
  int ms=begin?0:(int)clock.ElapsedMilliseconds;
  int count=begin?0:waveState[42],skip=0;
  while(skip<count&&ms-waveState[45+skip*TapStride]>=640)skip++;
  if(skip!=0){
   count-=skip;
   Array.Copy(waveState,43+skip*TapStride,waveState,43,count*TapStride);
  }
  if(count==TapLimit)return;
  int k=43+count*TapStride;
  waveState[42]=count+1;
  waveState[k]=(int)Math.Round(p.X*width/stage.ActualWidth);
  waveState[k+1]=(int)Math.Round(p.Y*height/stage.ActualHeight);
  waveState[k+2]=ms;waveState[k+3]=v[11];
  waveState[k+4]=v[RippleRange];waveState[k+5]=v[RippleFrequency];waveState[k+6]=v[RippleAmplitude];
  lastTap=ms*.001;
  if(begin)Start(ManualWaves);
 }
 void Render(double t,double dt){
  if(bmp==null)return;
  Array.Copy(scenery?bg:(textured?GlassField():blank),frame,bg.Length);
  int[] state=v;
  if(mode==ManualWaves){Array.Copy(v,waveState,v.Length);state=waveState;}
  int scene=compareGlass&&mode==0?9:mode==2&&v[ClickRipple]==1?7:mode;
  int speed=preview(frame,width,height,state,t,Math.Max(0.0,dt),PreviewDpi(),scene);
  // Only the small pointer is drawn on the transparent test area. The system
  // cursor uses its own desktop samples when the mouse enters the stage.
  if(!scenery&&!textured)for(int i=0;i<frame.Length;i++)if(frame[i]==keyPixel)frame[i]=0;
  bmp.WritePixels(new Int32Rect(0,0,width,height),frame,width*4,0);
  if(mode!=0||!hover)Text("Speed",speed.ToString());
 }
 string PreviewHelp(){
  if(mode==2&&v[ClickRipple]==1)return "点击涟漪 · 观察两道水波交错时的折射";
  if(mode==1)return "大方形 + Z 形对角线路径";
  if(mode==3)return "圆周调试 · "+v[16]+" px/s · 半径 "+v[17]+" px";
  if(mode==ReturnPreview)return "松开滑块后，观察水滴停下时的回弹";
  return IdleHelp();
 }
 void Start(int effect){
  mode=effect;clock.Restart();prev=0;
  ReadColorRoute();
  if(diagnostic!=null){reportFrames=dropFrames=0;frameDt=0;reportAt=1;}
  W<Button>("Play").Visibility=mode==3?Visibility.Collapsed:Visibility.Visible;
  Text("DebugReadout",mode==3?("圆周预览 · "+v[16]+" px/s · 半径 "+v[17]+" px"):"圆周运动已停止");
  Text("Help",PreviewHelp());
  Text("PlayText",mode==1?"停止绘制":"播放动效");
  W<System.Windows.Shapes.Path>("PlayIcon").Data=Geometry.Parse(mode==1?"M0,0 H11 V11 H0 Z":"M0,1 Q0,-1 2,0 L10,5 Q12,6 10,7 L2,12 Q0,13 0,11Z");
  Text("Speed","0");
  Render(0,0);
  timer.Interval=TimeSpan.FromMilliseconds(35);
 }
 void Frame(object sender,EventArgs args){
  if(closed||mode==0)return;
  double t=clock.Elapsed.TotalSeconds;
  // Let the slowest return finish before resetting the demonstration.
  double duration=mode==ReturnPreview?Math.Max(.95,.45+20.0/v[ReturnSpeed]):playDuration;
  if(mode==ManualWaves)duration=lastTap+.95;
  if(mode!=3&&t>=duration){
   Render(duration,.001);
   Start(0);
   return;
  }
  double dt=Math.Max(.0001,t-prev);
  if(diagnostic!=null){
   if(dt>period*1.45)dropFrames++;
   frameDt+=dt;reportFrames++;
   if(t>=reportAt){
    try{
     diagnostic.WriteLine(t.ToString("F3")+"s frames="+reportFrames+
      " misses="+dropFrames+" mean="+(1000.0*frameDt/Math.Max(1,reportFrames)).ToString("F2")+
      "ms monitor="+(1.0/period).ToString("F2")+"Hz");
    }catch(IOException){CloseFrameLog();}
    reportFrames=dropFrames=0;frameDt=0;reportAt=t+1.0;
   }
  }
  Render(t,dt);
  prev=t;
 }
 int checks=0;
 void Poll(){
  if(!Connected()){window.Close();return;}
  if(compareGlass&&mode==0&&checks%6==0)ReadColorRoute();
  if((loggingState==1||loggingState<0)&&(inSystem||diagnostic!=null)&&checks%30==0)RefreshLogging();
  if(v[ClickRipple]==1&&checks%10==0){
   int missing=Call(RippleUnavailable);
   if(missing>=0&&missing!=v[RippleUnavailable]){
    v[RippleUnavailable]=missing;if(mode==0)Text("Help",IdleHelp());
   }
  }
  if(checks%10==0&&(v[Material]==Liquid||(v[Material]==Invert&&v[SmoothInvert]==1))){
   int missing=Call(NoDesktop);
   if(missing>=0&&missing!=v[NoDesktop]){
    v[NoDesktop]=missing;if(mode==0)Text("Help",IdleHelp());
   }
  }
  if(++checks%10==0||mode==0&&!hover){
   int e=Call(0),w=Call(11);
   if(e>=0&&w>0&&(e!=v[0]||w!=v[11])){v[0]=e;v[11]=w;ShowValues();Render(0,.006);}
  }
  if(mode==0&&hover){int speed=Call(14);Text("Speed",Math.Max(speed,0).ToString());}
 }
 // Registration belongs to this Windows account. Copying an INI to another
 // PC must never enable startup there. Only the checkbox click writes to Run.
 const string RunKey=@"Software\Microsoft\Windows\CurrentVersion\Run";
 const string RunName="Waterdrop";
 static readonly string MainExe=Path.Combine(AppDomain.CurrentDomain.BaseDirectory,"Waterdrop.exe");
 static readonly string LoginCommand="\""+MainExe+"\" /silent";
 enum Startup { Off, Current, OtherCopy, Occupied, Unavailable }
 static Startup StartupEntry(RegistryKey key){
  object entry=key==null?null:key.GetValue(RunName,null,RegistryValueOptions.DoNotExpandEnvironmentNames);
  if(entry==null)return Startup.Off;
  string command=entry as string;
  if(String.Equals(command,LoginCommand,StringComparison.OrdinalIgnoreCase))return Startup.Current;
  if(command!=null&&command.StartsWith("\"",StringComparison.Ordinal)&&
     command.EndsWith("\\Waterdrop.exe\" /silent",StringComparison.OrdinalIgnoreCase))return Startup.OtherCopy;
  return Startup.Occupied;
 }
 Startup RefreshStartup(){
  Startup state=Startup.Off;
  if(!offline){
   try{
    using(RegistryKey key=Registry.CurrentUser.OpenSubKey(RunKey))state=StartupEntry(key);
   }catch(Exception){state=Startup.Unavailable;}
  }
  CheckBox box=W<CheckBox>("AutoStart");
  box.IsChecked=state==Startup.Current;
  box.IsEnabled=!offline&&state!=Startup.Unavailable&&state!=Startup.Occupied;
  box.Opacity=box.IsEnabled?1:.45;
  Text("StartupNote",state==Startup.Unavailable?"无法读取当前账户的启动项":
       state==Startup.Occupied?"同名启动项已被占用，未作更改":
       state==Startup.OtherCopy?"其他版本已设置自启动，开启可切换到此版本":
       "登录 Windows 后在系统托盘运行");
  return state;
 }
 void ChangeStartup(){
  if(offline)return;
  bool enable=W<CheckBox>("AutoStart").IsChecked==true;
  string issue=null;
  if(enable&&!File.Exists(MainExe))issue="找不到 Waterdrop.exe，请检查程序文件夹";
  else if(enable&&LoginCommand.Length>=260)issue="启动路径过长，请将程序移到较短的路径";
  else try{
   using(RegistryKey key=Registry.CurrentUser.CreateSubKey(RunKey)){
    if(key==null)throw new UnauthorizedAccessException();
    Startup old=StartupEntry(key);
    if(enable&&(old==Startup.Off||old==Startup.OtherCopy))
     key.SetValue(RunName,LoginCommand,RegistryValueKind.String);
    else if(!enable&&old==Startup.Current)key.DeleteValue(RunName,false);
   }
  }catch(Exception){issue="无法更改开机自启动，请检查 Windows 启动项权限";}
  Startup result=RefreshStartup();
  bool ok=result==(enable?Startup.Current:Startup.Off);
  Text("Status",issue??(ok?(enable?"已开启开机自启动":"已关闭开机自启动"):"启动项更改未生效，请检查 Windows 设置"));
 }
 bool inSystem=false,returnToDebug=false;
 void CloseFrameLog(){
  if(diagnostic==null)return;
  try{diagnostic.Dispose();}catch(IOException){}
  diagnostic=null;
 }
 void RefreshLogging(){
  int state=Call(LoggingEnabled);
  CheckBox box=W<CheckBox>("LogEnabled");
  box.IsEnabled=!offline&&state>=0;
  box.IsChecked=state>0;
  Text("LogNote",state<0?"暂时无法读取日志设置":
       state==2?"无法写入日志，请检查目录权限后重新开启":
       state==1?"仅保存在本机，可在托盘菜单标记闪烁":"排查问题时开启，关闭后保留已有日志");
  if(state==loggingState)return;
  loggingState=state;
  CloseFrameLog();
  if(state!=1)return;
  // Optional developer preview metrics follow the same switch.
  string path=Environment.GetEnvironmentVariable("WATERDROP_FRAME_LOG");
  if(String.IsNullOrEmpty(path))return;
  try{
   diagnostic=new StreamWriter(path,true){AutoFlush=true};
   reportFrames=dropFrames=0;frameDt=0;reportAt=clock.Elapsed.TotalSeconds+1;
  }catch(Exception){CloseFrameLog();}
 }
 void ChangeLogging(){
  int value=W<CheckBox>("LogEnabled").IsChecked==true?1:0;
  int saved=Call(LoggingEnabled,value);
  RefreshLogging();
  Text("Status",saved==-3?"无法创建日志，请检查文件夹权限和可用空间":
       saved==-4?"本次已关闭日志，未能保存设置":
       saved<0?"未能保存，请检查程序文件夹的写入权限":
       loggingState==2?"日志写入失败":saved==1?"已开启诊断日志":"已关闭诊断日志");
 }
 string previousStatus;
 void SystemPage(bool show){
  if(inSystem==show)return;
  if(show){
   returnToDebug=W<FrameworkElement>("DebugPanel").Visibility==Visibility.Visible;
   previousStatus=W<TextBlock>("Status").Text;
   Text("SystemBackText",returnToDebug?"返回调试":"返回外观");
   RefreshStartup();
   RefreshLogging();
  }
  inSystem=show;
  W<FrameworkElement>("Options").Visibility=!show&&!returnToDebug?Visibility.Visible:Visibility.Collapsed;
  W<FrameworkElement>("DebugPanel").Visibility=!show&&returnToDebug?Visibility.Visible:Visibility.Collapsed;
  W<FrameworkElement>("SystemPanel").Visibility=show?Visibility.Visible:Visibility.Collapsed;
  W<TextBlock>("KeyHint").Visibility=show?Visibility.Collapsed:Visibility.Visible;
  Text("Status",show?"更改将自动保存":previousStatus);
  Button button=W<Button>("SystemButton");
  button.Background=show?new SolidColorBrush(Color.FromArgb(26,0,0,0)):Brushes.Transparent;
  button.ToolTip=show?"返回上一页  Esc":"系统设置  Ctrl + ,";
  AutomationProperties.SetName(button,show?"返回上一页":"系统设置");
  if(show)W<Button>("SystemBack").Focus();else button.Focus();
 }
 void Wire(){
  Read();
  Toggle(OpenOnLaunch,"LaunchPanel");Toggle(HotkeyEnabled,"Shortcut");
  Toggle(AlwaysOnTop,"PinWindow");Toggle(Acrylic,"UseGlass");
  window.Topmost=v[AlwaysOnTop]==1;
  W<Button>("SystemButton").Click+=delegate{SystemPage(!inSystem);};
  W<Button>("SystemBack").Click+=delegate{SystemPage(false);};
  W<CheckBox>("AutoStart").Click+=delegate{ChangeStartup();};
  W<CheckBox>("LogEnabled").Click+=delegate{ChangeLogging();};
  RefreshLogging();
  W<Button>("ExitProgram").Click+=delegate{
   if(offline||!Connected()){window.Close();return;}
   // The tray owner restores all system roles and closes this panel on WM_DESTROY.
   if(!PostMessage(owner,WM_CLOSE,IntPtr.Zero,IntPtr.Zero)){
    Text("Status","未能退出，请从托盘菜单选择“退出并还原”");
    return;
   }
   W<Button>("ExitProgram").IsEnabled=false;
   Text("Status","正在还原系统指针并退出…");
  };
  W<Button>("OpenFolder").Click+=delegate{
   try{Process.Start(new ProcessStartInfo(AppDomain.CurrentDomain.BaseDirectory){UseShellExecute=true});}
   catch(Exception){Text("Status","无法打开程序文件夹");}
  };
  window.Activated+=delegate{if(inSystem)RefreshStartup();};
  Toggle(0,"Run");Toggle(2,"Stretch");Toggle(3,"ClickRing");Toggle(ClickRipple,"ClickRipple");Toggle(4,"Outline");Toggle(6,"Bounce");Toggle(15,"DragStretch");
  Toggle(SmoothInvert,"SmoothInvert");
  Toggle(MotionBlur,"UseMotionBlur");
  SliderLink(7,"Elastic");SliderLink(8,"Low");SliderLink(9,"High");
  SliderLink(ReturnSpeed,"ReturnSpeed");
  SliderLink(RippleRange,"RippleRange");SliderLink(RippleFrequency,"RippleFrequency");SliderLink(RippleAmplitude,"RippleAmplitude");
  SliderLink(Refraction,"Refraction");SliderLink(GlassBlur,"GlassBlur");
  Group(Material,"Materials",Materials);
  Group(1,"Sizes",new[]{"自动","36","45","54","63","72"});
  Group(10,"Curves",new[]{"渐进","自然","灵敏"});
  WirePresets();
  W<Button>("Dismiss").Click+=delegate{window.Close();};
  W<Button>("Minimize").Click+=delegate{window.WindowState=WindowState.Minimized;};
  W<Grid>("Header").MouseLeftButtonDown+=delegate(object s,MouseButtonEventArgs e){
   if(e.LeftButton==MouseButtonState.Pressed&&!e.Handled)window.DragMove();
  };
  W<Button>("CompareColor").Click+=delegate{
   compareGlass=!compareGlass;
   BackdropStyle();Start(0);
  };
  var gamutSlider=W<Slider>("GamutSlider");
  gamutSlider.ValueChanged+=delegate{SetGamut((int)Math.Round(gamutSlider.Value));};
  W<Button>("GamutToggle").Click+=delegate{SetGamut(gamut==0?previousGamut:0);};
  W<Grid>("Stage").PreviewMouseWheel+=delegate(object sender,MouseWheelEventArgs e){
   if(!compareGlass||mode!=0||gamut<0||gamut>100)return;
   SetGamut(Math.Max(0,Math.Min(100,gamut+5*Math.Sign(e.Delta))));
   e.Handled=true;
  };
  W<Button>("Backdrop").Click+=delegate{
   if(compareGlass){compareGlass=false;BackdropStyle();Start(0);return;}
   scenery=!scenery;
   BackdropStyle();
   if(mode==0)Render(0,.006);
  };
  W<Button>("Play").Click+=delegate{Start(mode==1?0:1);};
  W<Button>("DebugTab").Click+=delegate{W<FrameworkElement>("Options").Visibility=Visibility.Collapsed;W<FrameworkElement>("DebugPanel").Visibility=Visibility.Visible;Start(3);};
  W<Button>("BackToOptions").Click+=delegate{W<FrameworkElement>("DebugPanel").Visibility=Visibility.Collapsed;W<FrameworkElement>("Options").Visibility=Visibility.Visible;Start(0);};
  SliderLink(16,"DebugSpeed");SliderLink(17,"DebugRadius");
  W<Button>("Reset").Click+=delegate{Reset();};
  W<Grid>("Stage").MouseEnter+=delegate{hover=true;if(mode==0)Start(0);};
  W<Grid>("Stage").MouseLeave+=delegate{hover=false;if(mode==0)Start(0);};
  W<Grid>("Stage").MouseLeftButtonDown+=delegate(object sender,MouseButtonEventArgs e){
   if(v[0]==0&&mode!=3&&v[ClickRipple]==1)TapPreview(e.GetPosition((Grid)sender),(Grid)sender);
   else if(v[0]==0&&mode!=3)Start(2);
   else if(mode==1)Start(0);
  };

  window.PreviewKeyDown+=delegate(object s,KeyEventArgs e){
   if(e.Key==Key.Escape){
    e.Handled=true;
    if(inSystem)SystemPage(false);else window.Close();
   }else if(e.Key==Key.OemComma&&Keyboard.Modifiers==ModifierKeys.Control){
    e.Handled=true;
    SystemPage(true);
   }
  };
  window.Closed+=delegate{
   closed=true;timer.Stop();
   if(renderHooked){CompositionTarget.Rendering-=Frame;renderHooked=false;}
  };
  ShowValues();
  if(offline)ResizePreview();
  else{
   W<Grid>("Stage").Loaded+=delegate{ResizePreview();};
   W<Grid>("Stage").SizeChanged+=delegate{ResizePreview();};
  }
  window.Loaded+=delegate{
   if(!renderHooked){CompositionTarget.Rendering+=Frame;renderHooked=true;}
  };
  timer.Tick+=delegate{if(!closed)Poll();};
  window.Closed+=delegate{CloseFrameLog();};
 }
 void Run(string[] args){
  if(args.Length>0&&args[0]=="/render")offline=true;
  if(!offline){
   if(args.Length!=1||!uint.TryParse(args[0],out pid)){
    Process.Start(MainExe,"/settings");return;
   }
   owner=FindWindow("Waterdrop.Inverted.Cursor.1",null);
   if(!Connected())return;
  }
  Application app=new Application();
  using(Stream s=Asset("panel.xaml"))window=(Window)XamlReader.Load(s);
  if(!offline)SetupGlass();
  Wire();
  FrameworkElement layout=W<Grid>("Layout");
  Rect area=SystemParameters.WorkArea;
  double ratio=Math.Min(1,Math.Min((area.Width-32)/956,(area.Height-32)/738));
  if(!offline&&ratio<1){layout.LayoutTransform=new ScaleTransform(ratio,ratio);window.Width=956*ratio;window.Height=738*ratio;}
  if(offline){
   FrameworkElement root=W<Grid>("Root");
   root.Measure(new Size(956,738));root.Arrange(new Rect(0,0,956,738));root.UpdateLayout();
   var shot=new RenderTargetBitmap(1195,923,120,120,PixelFormats.Pbgra32);shot.Render(root);
   var encoder=new PngBitmapEncoder();encoder.Frames.Add(BitmapFrame.Create(shot));
   using(var dest=File.Create("settings.png"))encoder.Save(dest);
   return;
  }
  window.ContentRendered+=delegate{window.Activate();};
  timer.Start();
  app.Run(window);
 }
 [STAThread] static int Main(string[] args){
  try{new PanelApp().Run(args);return 0;}
  catch(Exception ex){
   if(args.Length>0&&args[0]=="/render")File.WriteAllText("render-error.txt",ex.ToString());
   else MessageBox.Show("无法打开设置窗口，请确认预览组件在程序目录中。\n"+ex.Message,"Waterdrop");
   return 1;
  }
 }
}
