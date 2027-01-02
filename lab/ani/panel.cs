using System;
using System.Windows;
using System.Windows.Media;
using System.Windows.Markup;
using System.Windows.Controls;
using System.Windows.Threading;
using System.Diagnostics;
using System.IO;
using System.Reflection;
using System.Runtime.InteropServices;
using System.Windows.Interop;
[assembly:AssemblyVersion("5.37.0.0")]
[assembly:AssemblyInformationalVersion("5.37_ANI_Lab")]
[assembly:AssemblyProduct("Waterdrop ANI Lab")]
class LabPanel {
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
 [DllImport("user32",CharSet=CharSet.Unicode)] static extern IntPtr FindWindow(string cls,string name);
 [DllImport("user32")] static extern uint GetWindowThreadProcessId(IntPtr w,out uint pid);
 [DllImport("user32",CharSet=CharSet.Unicode)] static extern IntPtr SendMessageTimeout(IntPtr w,uint msg,IntPtr a,IntPtr b,uint flags,uint timeout,out IntPtr result);
 [DllImport("user32",CharSet=CharSet.Unicode)] static extern bool PostMessage(IntPtr hwnd,uint message,IntPtr w,IntPtr l);
 const uint Get=0x8000+200,Set=0x8000+201;
 readonly DispatcherTimer timer=new DispatcherTimer{Interval=TimeSpan.FromMilliseconds(300)};
 IntPtr owner;
 uint pid;
 Window window;
 bool connected;
 const int First=14,Last=17,SelectGroup=20;
 int mode=First,previous=-1;
 uint answers=0;
 DateTime feedbackUntil;
 static readonly Brush Ink=new SolidColorBrush(Color.FromRgb(29,30,32));
 static readonly Brush Idle=new SolidColorBrush(Color.FromArgb(206,255,255,255));
 static readonly Brush Green=new SolidColorBrush(Color.FromRgb(25,134,92));
 static string MainExe{get{return Path.Combine(AppDomain.CurrentDomain.BaseDirectory,"Waterdrop.exe");}}
 T W<T>(string n) where T:FrameworkElement {return (T)window.FindName(n);}
 Button B(string n){return W<Button>(n);}
 void Text(string n,string s){W<TextBlock>(n).Text=s;}
 bool Alive(){
  uint actual;
  return owner!=IntPtr.Zero&&GetWindowThreadProcessId(owner,out actual)!=0&&actual==pid;
 }
 int Call(uint msg,int id,int value=0){
  IntPtr result;
  if(!Alive()||SendMessageTimeout(owner,msg,(IntPtr)id,(IntPtr)value,2,500,out result)==IntPtr.Zero)return -1;
  return result.ToInt32();
 }
 void Material(){
  IntPtr hwnd=new WindowInteropHelper(window).Handle;
  HwndSource src=HwndSource.FromHwnd(hwnd);
  src.CompositionTarget.BackgroundColor=Colors.Transparent;
  Attr(hwnd,33,2);Attr(hwnd,20,0);
  Margins margins=new Margins{left=-1,right=-1,top=-1,bottom=-1};
  bool glass=Transparent()&&DwmExtendFrameIntoClientArea(hwnd,ref margins)==0&&SetAcrylic(hwnd,true);
  if(!glass)W<Border>("Glass").Background=new SolidColorBrush(Color.FromRgb(239,240,243));
 }
 void Highlight(Button b,bool selected){
  b.Background=selected?Ink:Idle;
  b.Foreground=selected?Brushes.White:Ink;
 }
 static readonly string[] labels={"192 × 192（对照）","240 × 240","248 × 248","256 × 256"};
 static readonly string[] diagnostics={
  "本轮建议先开启 DXGI。只记录光标信息，不读取或保存桌面画面。",
  "正在连接当前屏幕，切换显示器时会重新连接。",
  "已连接，尚未收到独立光标信息。可继续正常对照。",
  "已收到光标元数据。屏幕最终是否闪烁仍以实际观察为准。",
  "当前系统或显示器不可用。关闭后可重试，其他记录仍可用。",
  "已暂停。继续实验后会重新连接。"
 };
 int dxgi=-1;
 bool Available(int i){return ((previous>>13)&(1<<(i-First)))!=0;}
 static string Describe(int o,bool brief){
  if(o==0)return "未记录";
  string s="";
  if((o&1)!=0)s="未见闪烁";
  if((o&2)!=0)s+="按下、";
  if((o&4)!=0)s+="起拖、";
  if((o&8)!=0)s+="移动、";
  if((o&16)!=0)s+="松开、";
  if((o&30)!=0)s=s.TrimEnd('、')+(brief?"闪":"时闪烁");
  if(s=="")s="闪烁未选";
  s+=" · ";
  if((o&224)==0)s+="外观未选";
  else if((o&32)!=0)s+="外观正常";
  else{
   if((o&64)!=0)s+="变大";
   if((o&192)==192)s+="、";
   if((o&128)!=0)s+="发糊";
  }
  return s;
 }
 int Answer(int i){return (int)((answers>>(8*(i-First)))&255u);}
 void Feedback(string message){
  feedbackUntil=DateTime.UtcNow.AddSeconds(2);
  Text("Notice",message);
 }
 void Refresh(){
  int state=Call(Get,0);
  if(state<0){
   if(!Alive()){connected=false;window.Close();return;}
   Text("Status","等待主程序");return;
  }
  bool running=(state&16)!=0,hot=(state&32)!=0,marker=(state&64)!=0,ok=(state&4096)!=0;
  int next=First+(state&15);
  if(next<First||next>Last)return;
  int lo=Call(Get,4),hi=Call(Get,7);
  if(lo<0||hi<0)return;
  uint result=(uint)lo|((uint)hi<<16);
  if(previous!=state||answers!=result){
   previous=state;mode=next;answers=result;
   for(int i=First;i<=Last;i++){
    Button group=B("G"+i);
    group.IsEnabled=Available(i);
    Highlight(group,i==mode);
    Text("Answer"+i,Available(i)?Describe(Answer(i),true):"系统不支持");
    group.ToolTip=(state&(1<<(7+i-First)))!=0?"Ctrl + Alt + "+(i-First+1):"本组快捷键已被占用";
   }
   for(int i=0;i<8;i++){
    Button b=B("V"+i);
    b.IsEnabled=Available(mode);
    Highlight(b,(Answer(mode)&(1<<i))!=0);
   }
   W<System.Windows.Shapes.Ellipse>("Light").Fill=ok&&running?Green:Brushes.Gray;
   B("Pause").Content=running?"暂停实验":"继续实验";
   B("Mark").IsEnabled=running&&ok;
   Text("Question","A"+mode+" 的观察结果");
   string modes=((state>>7)&15)==15?"Ctrl + Alt + 1 至 4 切组":"部分切组键已占用，请点按钮";
   Text("Keys",modes+"     ·     "+(marker?"Ctrl + Alt + F10 标记":"请用按钮标记")+"     ·     "+(hot?"Ctrl + Alt + F9 暂停":"请用按钮暂停"));
  }
  int probe=Call(Get,6);
  if(probe>=0&&probe<diagnostics.Length&&probe!=dxgi){
   dxgi=probe;Text("DxgiState",diagnostics[probe]);
   B("Dxgi").Content=probe==0?"开启 DXGI":"关闭 DXGI";
   Highlight(B("Dxgi"),probe!=0);
  }
  Text("Status",ok?"A"+mode+(running?"  进行中":"  已暂停"):"日志不可用");
  int count=Call(Get,1),hz=Call(Get,2),marks=Call(Get,3),moves=Call(Get,5);
  if(count>=0&&hz>=0&&marks>=0&&moves>=0)
   Text("Metrics",hz+" Hz     ·     重复提交 "+count+" 次     ·     移动或缩放 "+moves+" 次     ·     本组标记 "+marks+" 次");
  if(DateTime.UtcNow>=feedbackUntil){
   int answer=Answer(mode);
   string note=answer==0?"只在窗口刚移动时闪一下，请选“起拖闪”。切组时的变化不计入结果。":
    (answer&31)==0?"外观已记录。请再选一项闪烁结果，没闪时选“未见闪烁”。":
    (answer&224)==0?"闪烁已记录。请再选一项外观结果，变大和发糊可以同时选择。":
    "本组结果已记录。可切换到其他组，或复制结果。";
   Text("Notice",note);
  }
 }
 void Do(int id,int value=0){
  feedbackUntil=DateTime.MinValue;
  int state=Call(Set,id,value);
  if(state<0)Feedback("主程序暂未响应，请稍后重试。");
  else if(id==SelectGroup&&(First+(state&15)!=value||(state&16)==0))Feedback("未能启用该组，请以面板显示的当前组为准。");
  Refresh();
 }
 void AnswerClick(int bit){
  int old=Answer(mode);
  int answer;
  if(bit==1)answer=(old&~30)^1;
  else if(bit<32)answer=(old&~1)^bit;
  else if(bit==32)answer=(old&~192)^32;
  else answer=(old&~32)^bit;
  Do(14,(mode<<8)|answer);
 }
 void Copy(){
  string message="Waterdrop 5.37_ANI_Lab";
  for(int i=First;i<=Last;i++)message+=Environment.NewLine+"A"+i+" "+labels[i-First]+"   "+
    (Available(i)?Describe(Answer(i),false):"系统不支持");
  try{Clipboard.SetText(message);Feedback("四组结果已复制，可以直接粘贴到对话中。");}
  catch(ExternalException){Feedback("剪贴板正被其他应用占用，请稍后再复制。");}
 }
 bool tracking,firstMoving,firstCursor;
 IntPtr Observe(IntPtr hwnd,int msg,IntPtr w,IntPtr l,ref bool handled){
  // Observe only this panel. Never handle, suppress or replace any message.
  int id=-1;
  switch(msg){
   case 0xA1:if(w.ToInt32()==2){id=0;tracking=true;firstMoving=firstCursor=false;}break;
   case 0x215:id=1;break;
   case 0x231:id=2;tracking=true;firstMoving=false;break;
   case 0x216:if(!firstMoving){id=3;firstMoving=true;}break;
   case 0x232:id=4;tracking=false;break;
   case 0xA2:id=5;tracking=false;break;
   case 0x202:if(tracking){id=6;tracking=false;}break;
   case 0x20:if(tracking&&!firstCursor){id=7;firstCursor=true;}break;
   case 0x1F:if(tracking){id=8;tracking=false;}break;
  }
  if(id>=0&&connected)PostMessage(owner,0x8000+202,(IntPtr)id,(IntPtr)unchecked((int)Stopwatch.GetTimestamp()));
  return IntPtr.Zero;
 }
 void Run(string[] args){
  if(args.Length!=1||!uint.TryParse(args[0],out pid)){
   Process.Start(MainExe,"/settings");return;
  }
  owner=FindWindow("Waterdrop.Inverted.Cursor.1",null);
  if(!Alive())return;
  connected=true;
  Application app=new Application();
  using(Stream s=Assembly.GetExecutingAssembly().GetManifestResourceStream("panel.xaml"))window=(Window)XamlReader.Load(s);
  Rect area=SystemParameters.WorkArea;
  double fit=Math.Min(1,Math.Min((area.Width-16)/window.Width,(area.Height-16)/window.Height));
  if(fit>0&&fit<1){window.Width*=fit;window.Height*=fit;}
  for(int n=First;n<=Last;n++){
   int i=n;B("G"+i).Click+=delegate{Do(SelectGroup,i);};
  }
  for(int n=0;n<8;n++){
   int i=n;B("V"+i).Click+=delegate{AnswerClick(1<<i);};
  }
  B("Minimize").Click+=delegate{window.WindowState=WindowState.Minimized;};
  B("Dismiss").Click+=delegate{window.Close();};
  B("Logs").Click+=delegate{Do(13);};
  B("Copy").Click+=delegate{Copy();};
  B("Mark").Click+=delegate{Do(12);};
  B("Pause").Click+=delegate{Do(11);};
  B("Dxgi").Click+=delegate{Do(16);};
  window.SourceInitialized+=delegate{
   HwndSource.FromHwnd(new WindowInteropHelper(window).Handle).AddHook(Observe);
   Material();
  };
  window.Loaded+=delegate{Refresh();timer.Start();};
  timer.Tick+=delegate{Refresh();};
  window.Closed+=delegate{
   timer.Stop();
   if(connected&&Alive())PostMessage(owner,Set,(IntPtr)15,IntPtr.Zero);
  };
  app.Run(window);
 }
 [STAThread] public static void Main(string[] args){
  LabPanel panel=new LabPanel();
  try{panel.Run(args);}
  catch(Exception e){
   if(panel.connected&&panel.Alive())PostMessage(panel.owner,Set,(IntPtr)15,IntPtr.Zero);
   MessageBox.Show("无法打开实验面板。"+Environment.NewLine+e.Message,"Waterdrop Lab");
  }
 }
}

