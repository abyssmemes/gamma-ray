using System;
using System.Drawing;
using System.IO;
using System.Linq;
using System.Reflection;
using System.Windows.Forms;

// Shared with the runtime, including the five artist presets and slider limits.
sealed class Atmosphere : StudioWindow {
    static readonly int[][] spec=ReadFields();
    static readonly string[] labels={
        "Азимут солнца","Высота солнца","Прямой свет","Рассеянный свет",
        "Солнце · красный","Солнце · зелёный","Солнце · синий","Облачность",
        "Экспозиция","Контраст","Насыщенность","Свечение",
        "Дальняя дымка","Плотность тумана","Высота слоя","Спад по высоте",
        "Туман · красный","Туман · зелёный","Туман · синий","Лучи в воздухе",
        "Направление ветра","Скорость ветра","Порывы","Завихрения",
        "Дождь","Морось","Листья","Пыль",
        "Пыльца","Импульс воздуха","Намокание","Качество",
        "Просвет · красный","Просвет · зелёный","Просвет · синий","Азимут просвета",
        "Сила просвета","Затемнение облаков","Низкая дымка","Рябь",
        "Дымка X","Высота Y","Дымка Z","Азимут луча","Наклон вниз","Масштаб по XZ","Масштаб по Y","Доп. плотность",
        "Центр X","Высота Y","Центр Z","Радиус влияния","Небо · красный","Небо · зелёный","Небо · синий","Сила подсветки",
        "Час старта","Длина суток","Свет луны","Ночное небо","Период погоды","Дождь на пике","Облака на пике","Отражённый свет",
        "Лампа X","Высота Y","Лампа Z","Радиус","Лампа · красный","Лампа · зелёный","Лампа · синий","Мощность"
    };
    static readonly string[] quality={"Без частиц","Экономное","Среднее","Высокое"};
    static readonly string[] headings={"Солнце","Цвет","Ветер","Частицы","Горизонт","Дымка","Свет неба","Сутки","Лампа"};
    static readonly string[] tips={
        "Азимут 0° направляет солнце вдоль +Z. Цвет задают три независимых множителя.",
        "Высота слоя задаётся в мировых метрах. Чем больше спад, тем выше поднимается туман.",
        "Порывы идут волной по траве, кронам и туману. Завихрения отклоняют стебли и частицы.",
        "Качество 0–3 задаёт до 0, 8192, 16 384 или 32 768 частиц и точность расчёта тумана. Высокое качество включает объёмные облака.",
        "Просвет у горизонта регулируется отдельно от солнца. Дымка сгущается вблизи высоты слоя.",
        "Солнце и луна освещают весь туман. Здесь задаётся дополнительная область дымки. При нулевой плотности остаётся общий туман.",
        "Поставьте центр над просветом в кронах. Подсветка плавно ослабевает до границы радиуса и работает без дополнительной дымки.",
        "Ноль минут фиксирует солнце. Период фронта задаётся в секундах, ноль отключает фронт. Облака на пике и дождь меняются плавно.",
        "Положительная мощность включает постоянный свет, отрицательная задаёт мощность ночной лампы. Ноль выключает свет."
    };
    static int[][] ReadFields(){
        using(var s=Assembly.GetExecutingAssembly().GetManifestResourceStream("GammaWeather.inc"))
        using(var reader=new StreamReader(s)){
            var fields=reader.ReadToEnd().Split(new[]{'\r','\n'},StringSplitOptions.RemoveEmptyEntries)
                .Select(line=>line.Trim().TrimEnd(')').Split(',').Skip(1).Select(int.Parse).ToArray()).ToArray();
            if(fields.Length!=96||fields.Any(row=>row.Length!=7))throw new InvalidDataException("Ошибка схемы погоды.");
            return fields;
        }
    }
    internal static int[] Preset(int id){return spec.Select(row=>row[id+2]).ToArray();}
    static void Validate(int[] values){
        if(values.Length!=spec.Length||values.Where((v,i)=>v<spec[i][0]||v>spec[i][1]).Any())
            throw new InvalidDataException("Параметры освещения за допустимыми пределами.");
    }
    internal static int[] LoadProfile(string file){
        if(!File.Exists(file))return Preset(0);
        using(var stream=new FileStream(file,FileMode.Open,FileAccess.Read,FileShare.Read|FileShare.Delete))
        using(var r=new BinaryReader(stream)){
            int magic=stream.Length>=4?r.ReadInt32():0;
            int count=magic==0x31575247?48:magic==0x32575247?56:magic==0x33575247?spec.Length:0;
            if(count==0||stream.Length!=4+4*count)
                throw new InvalidDataException("Повреждён файл environment.grw.");
            var values=Preset(0);
            for(int i=0;i<count;i++)values[i]=r.ReadInt32();
            Validate(values);
            if(count==48){
                Array.Copy(values,40,values,48,3);
                values[51]=values[46]*3;
                values[52]=88;values[53]=100;values[54]=84;values[55]=Math.Min(100,values[47]);
            }
            return values;
        }
    }
    internal static void WriteProfile(string file,int[] values){
        Validate(values);
        string temp=file+"."+Guid.NewGuid().ToString("N")+".tmp";
        try{
            using(var writer=new BinaryWriter(File.Open(temp,FileMode.CreateNew,FileAccess.Write))){
                writer.Write(0x33575247);
                foreach(var v in values)writer.Write(v);
            }
            if(File.Exists(file))File.Replace(temp,file,null);
            else File.Move(temp,file);
        }finally{if(File.Exists(temp))File.Delete(temp);}
    }
    readonly Button lut;
    readonly Button[] tabs=new Button[headings.Length];
    readonly Label[] names=new Label[8],units=new Label[8];
    readonly TrackBar[] bars=new TrackBar[8];
    readonly NumericUpDown[] inputs=new NumericUpDown[8];
    readonly Label tip,status;
    readonly string path;
    readonly Panel tint;
    readonly ComboBox lampSlot=new ComboBox{DropDownStyle=ComboBoxStyle.DropDownList};
    int LampOffset {get{return page==8?lampSlot.SelectedIndex*8:0;}}
    int[] values;
    bool changing,dirty;
    int page;
    void RefreshTint(){
        var i=page==0?4:page==4?32:page==6?52:page==8?68+LampOffset:16;
        tint.BackColor=Color.FromArgb(Math.Min(255,values[i]*2),Math.Min(255,values[i+1]*2),Math.Min(255,values[i+2]*2));
        tint.Top=page==0||page==6||page==8?337:181;
        tint.Visible=page==0||page==2||page==4||page==6||page==8;
    }
    void Change(int r,int raw){
        if(changing)return;
        changing=true;
        int i=8*page+r;values[i+LampOffset]=raw;
        bars[r].Value=raw;inputs[r].Value=raw/Divisor(i);
        if(i==31)units[r].Text=quality[raw];
        changing=false;dirty=true;RefreshTint();
        status.Text="Есть изменения. Сохраните их, чтобы обновить Horizon.";
    }
    static decimal Divisor(int i){return i==8||i==45?100:i==21||(i>=40&&i<=42)||i==46||(i>=48&&i<=51)||(i>=64&&i<=67)?10:1;}
    internal void ShowPage(int n){
        page=n;changing=true;
        lampSlot.Visible=page==8;lut.Visible=page==1;
        for(int j=0;j<tabs.Length;j++){
            tabs[j].BackColor=j==page?Studio.Mint:Color.FromArgb(49,72,78);
            tabs[j].ForeColor=j==page?Studio.Ink:Studio.Paper;
        }
        for(int r=0;r<8;r++){
            int i=page*8+r;
            bool running=values[57]>0;
            names[r].Text=running&&i==0?"Азимут восхода":running&&i==1?"Высота в полдень":labels[i];
            var bar=bars[r];var num=inputs[r];
            // GRW retains the two legacy angles for file compatibility.
            // Show the direction of travel, opposite the direction to the sun.
            bool derived=i==43||i==44;
            var shown=i==43?(values[0]<0?values[0]+180:values[0]-180):i==44?values[1]:values[i+LampOffset];
            if(running&&derived){
                int arc=((values[56]+6)%12)*15;
                shown=i==43?(values[0]+arc+360)%360-180:(int)Math.Round(values[1]*Math.Sin(arc*Math.PI/180));
            }
            bar.Enabled=num.Enabled=!derived;
            bar.SetRange(spec[i][0],spec[i][1]);bar.Value=shown;
            num.DecimalPlaces=Divisor(i)==100?2:Divisor(i)==10?1:0;
            num.Increment=1/Divisor(i);
            num.Minimum=spec[i][0]/Divisor(i);num.Maximum=spec[i][1]/Divisor(i);
            num.Value=shown/Divisor(i);
            units[r].Width=i==31?125:52;
            units[r].Text=i==56?"ч":i==57?"мин":i==60?"с":i==31?quality[values[i]]:i==8?"EV":i==0||i==1||i==20||i==35||i==43||i==44?"°":i==14||i==15||(i>=40&&i<=46)||(i>=48&&i<=51)||(i>=64&&i<=67)?"м":i==21?"м/с":"%";
        }
        tip.Text=tips[n];RefreshTint();changing=false;
        if(values[57]>0&&n==5)tip.Text="Углы показаны на час старта. Солнце и луна освещают весь туман. Здесь меняются положение, размер и плотность дополнительной дымки.";
    }
    void ApplyProfile(bool run){
        WriteProfile(path,values);dirty=false;
        status.Text="Сохранено. В окне Horizon нажмите 0 для профиля проекта.";
        if(run){DialogResult=DialogResult.OK;Close();}
    }
    internal Atmosphere(string file){
        path=file;
        values=LoadProfile(file);
        Studio.Setup(this,"Свет и погода",838,638);
        Studio.Text(this,"Свет и погода",26,12,540,46,21,Studio.Paper,true);
        Studio.Text(this,"Horizon",340,23,180,26,10,Studio.Faint).TextAlign=ContentAlignment.MiddleRight;
        lampSlot.Items.AddRange(new object[]{"Источник 1","Источник 2","Источник 3","Источник 4"});
        lampSlot.SetBounds(560,22,245,28);lampSlot.SelectedIndex=0;
        lampSlot.SelectedIndexChanged+=(s,e)=>ShowPage(8);
        Controls.Add(lampSlot);
        lut=Studio.Action(this,"Цветовая таблица · LUT",560,17,245,()=>ColourTable.Edit(this,path));
        for(int i=0;i<5;i++){
            int id=i;
            string[] captions={"Рассвет","Морось","Ливень","Осенний вечер","Топь"};
            Studio.Action(this,captions[i],28+157*i,68,150,()=>{
                values=Preset(id);dirty=true;ShowPage(page);status.Text="Выбран профиль «"+captions[id]+"». Изменены все разделы.";
            });
        }
        for(int i=0;i<tabs.Length;i++){
            int id=i;
            tabs[i]=Studio.Action(this,headings[i],28+87*i,123,83,()=>ShowPage(id));
        }
        for(int i=0;i<8;i++){
            int r=i,y=180+i*39;
            names[i]=Studio.Text(this,"",30,y,175,30,10,Studio.Paper);
            var bar=new TrackBar{AutoSize=false,TickStyle=TickStyle.None,BackColor=Studio.Ink};
            bar.SetBounds(211,y,365,29);
            bars[i]=bar;Controls.Add(bar);
            var num=new NumericUpDown{BackColor=Studio.Paper,ForeColor=Studio.Ink,TextAlign=HorizontalAlignment.Right};
            num.SetBounds(588,y,87,28);inputs[i]=num;Controls.Add(num);
            units[i]=Studio.Text(this,"",687,y-1,125,28,10,Studio.Faint);
            bar.ValueChanged+=(s,e)=>Change(r,bar.Value);
            num.ValueChanged+=(s,e)=>Change(r,(int)Math.Round(num.Value*Divisor(page*8+r)));
        }
        tint=new Panel();tint.SetBounds(743,337,57,102);Controls.Add(tint);tint.BringToFront();
        tip=Studio.Text(this,"",28,490,785,40,10,Studio.Mint);
        status=Studio.Text(this,"Параметры действуют на текущий проект.",28,540,378,77,10,Studio.Faint);
        Studio.Action(this,"Сохранить",420,556,154,()=>ApplyProfile(false));
        Studio.Action(this,"Сохранить и запустить",586,556,221,()=>ApplyProfile(true),true);
        KeyDown+=(s,e)=>{
            if(e.Control&&e.KeyCode==Keys.S){e.SuppressKeyPress=true;Studio.Guard(this,()=>ApplyProfile(false));}
        };
        FormClosing+=(s,e)=>{
            if(dirty&&MessageBox.Show(this,"Закрыть без сохранения погоды?","Gamma-Ray",
                MessageBoxButtons.YesNo,MessageBoxIcon.Question)!=DialogResult.Yes)e.Cancel=true;
        };
        ShowPage(0);
    }
}
