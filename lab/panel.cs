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
[assembly:AssemblyVersion("5.34.0.0")]
[assembly:AssemblyInformationalVersion("5.34_Lab")]
[assembly:AssemblyProduct("Waterdrop Lab")]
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
 int mode=1,answers=0,previous=-1;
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
 static string Describe(int o,bool brief){
  if(o==0)return "未记录";
  if(o==1)return "未见闪烁";
  string s="";
  if((o&2)!=0)s+="按下、";
  if((o&4)!=0)s+="拖动、";
  if((o&8)!=0)s+="松开、";
  return s.TrimEnd('、')+(brief?"闪":"时闪烁");
 }
 int Answer(int i){return (answers>>(4*(i-1)))&15;}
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
  bool running=(state&8)!=0,hot=(state&16)!=0,marker=(state&32)!=0,ok=(state&1024)!=0;
  int next=state&7;
  if(next<1||next>4)return;
  int result=Call(Get,4);
  if(result<0)return;
  if(previous!=state||answers!=result){
   previous=state;mode=next;answers=result;
   for(int i=1;i<=4;i++){
    string key="G"+i;
    Highlight(B(key),i==mode);
    Text("Answer"+i,Describe(Answer(i),true));
    B(key).ToolTip=(state&(1<<(5+i)))!=0?"Ctrl + Alt + "+i:"本组快捷键已被占用";
   }
   for(int i=0;i<4;i++)Highlight(B("V"+i),(Answer(mode)&(1<<i))!=0);
   W<System.Windows.Shapes.Ellipse>("Light").Fill=ok&&running?Green:Brushes.Gray;
   B("Pause").Content=running?"暂停实验":"继续实验";
   B("Mark").IsEnabled=running&&ok;
   Text("Question","A"+mode+" 的观察结果");
   string modes=((state>>6)&15)==15?"Ctrl + Alt + 1 至 4 切组":"部分切组快捷键不可用，可点击上方按钮";
   Text("Keys",modes+"     ·     "+(marker?"Ctrl + Alt + F10 标记闪烁":"可点击下方按钮标记闪烁"));
  }
  Text("Status",ok?"A"+mode+(running?"  进行中":"  已暂停"):"日志不可用");
  int count=Call(Get,1),hz=Call(Get,2),marks=Call(Get,3),moves=Call(Get,5);
  if(count>=0&&hz>=0&&marks>=0&&moves>=0)
   Text("Metrics",hz+" Hz     ·     本轮重复提交 "+count.ToString("N0")+" 次     ·     移动或缩放 "+moves+" 次     ·     本组标记 "+marks+" 次");
  if(DateTime.UtcNow>=feedbackUntil)Text("Notice",hot?"A3 和 A4 可能连续闪烁。按 Ctrl + Alt + F9 暂停并还原系统指针。":"A3 和 A4 可能连续闪烁。暂停快捷键不可用，请用暂停按钮或托盘菜单。");
 }
 void Do(int id,int value=0){
  feedbackUntil=DateTime.MinValue;
  if(Call(Set,id,value)<0)Feedback("主程序暂未响应，请稍后重试。");
  Refresh();
 }
 void AnswerClick(int bit){
  int old=Answer(mode);
  int value=bit==1?(old==1?0:1):((old&14)^bit);
  Do(8,(mode<<4)|value);
 }
 void Copy(){
  string message="Waterdrop 5.34_Lab";
  for(int i=1;i<=4;i++)message+=Environment.NewLine+"A"+i+(i%2==1?" ANI":" CUR")+
    (i<=2?" 固定   ":" 重复   ")+Describe(Answer(i),false);
  try{Clipboard.SetText(message);Feedback("四组结果已复制，可以直接粘贴到对话中。");}
  catch(ExternalException){Feedback("剪贴板正被其他应用占用，请稍后再复制。");}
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
  for(int n=1;n<=4;n++){
   int i=n;
   B("G"+i).Click+=delegate{Do(i);};
   B("V"+(i-1)).Click+=delegate{AnswerClick(1<<(i-1));};
  }
  B("Minimize").Click+=delegate{window.WindowState=WindowState.Minimized;};
  B("Dismiss").Click+=delegate{window.Close();};
  B("Logs").Click+=delegate{Do(7);};
  B("Copy").Click+=delegate{Copy();};
  B("Mark").Click+=delegate{Do(6);};
  B("Pause").Click+=delegate{Do(5);};
  window.SourceInitialized+=delegate{Material();};
  window.Loaded+=delegate{Refresh();timer.Start();};
  timer.Tick+=delegate{Refresh();};
  window.Closed+=delegate{
   timer.Stop();
   if(connected&&Alive())PostMessage(owner,Set,(IntPtr)9,IntPtr.Zero);
  };
  app.Run(window);
 }
 [STAThread] public static void Main(string[] args){
  LabPanel panel=new LabPanel();
  try{panel.Run(args);}
  catch(Exception e){
   if(panel.connected&&panel.Alive())PostMessage(panel.owner,Set,(IntPtr)9,IntPtr.Zero);
   MessageBox.Show("无法打开实验面板。"+Environment.NewLine+e.Message,"Waterdrop Lab");
  }
 }
}
