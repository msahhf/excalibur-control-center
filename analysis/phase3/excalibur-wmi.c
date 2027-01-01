// SPDX-License-Identifier: GPL-2.0
/*
 * excalibur-wmi.c — read-only hwmon driver for CASPER EXCALIBUR G870 (NLXB 001)
 *
 * Tek telemetri kaynagi: ACPI-WMI RW_GMWMI data block'u uzerinden GET 0x200.
 *   GUID     : 644C5791-B7B0-4123-A90B-E93876E0DAAD
 *   instance : 0
 *   istek    : a0 = 0xFA00 (GET), a1 = 0x0200   (32 byte)
 *
 * DSDT kaniti (WSAA, GWF0==0xFA00 && GWF1==0x0200) bu dalda YALNIZCA okuma yapar:
 *   DAT2 = ECRD(RTMP)  (CPU sicaklik)
 *   DAT3 = ECRD(VGAT)  (GPU sicaklik)
 *   DAT4 = (FS1H<<8)|FS1L  (CPU fan tach)
 *   DAT5 = (FS2H<<8)|FS2L  (GPU fan tach)
 * Hicbir ECWT / hardware write yoktur.
 *
 * wmidev_set_block() WMI adiyla "set block" olsa da, 0xFA00/0x0200 icin firmware
 * yalnizca OKUMA dalini calistirir (istegi BUFF'e yazip EC'den okur); baska komut
 * (herhangi bir SET) gonderilmez. Bu yuzden salt-okuma icin guvenlidir.
 *
 * OPSIYONEL yapilandirma okumalari (read_config) — yine YALNIZCA GET:
 *   GET 0xFA00 / a1 = 0x0205 -> a2 = kart/model profili (1 = NLXB)
 *   GET 0xFA00 / a1 = 0x0300 -> a2 = EC guc modu (APMD; 0=HighPerf 1=Gaming 2=Office)
 * DSDT ILE DOGRULANDI (2026-12-15; dsdt.aml sha256
 * fa597618306944a626da870f5d9d83ac000ed1ff402e174f9a7c063cd6fc54de, iasl 20260930):
 *   * 0x0205 dali yalnizca "DAT0 = 0; DAT1 = 0; DAT2 = 1" yazar; hicbir
 *     ECRD/ECWT cagrisi yoktur (EC'ye hic dokunmaz).
 *   * 0x0300 dali yalnizca "DAT2 = ECRD(APMD)" okur.
 *   * GET zincirinin sonunda Else YOKTUR: taninmayan bir GET kodu hicbir sey
 *     yapmaz (ne EC okumasi ne yazmasi).
 * Buna ragmen bu iki kod bu makinede DAHA ONCE HIC gonderilmedi, bu yuzden
 * varsayilan KAPALIDIR (read_config=0) ve yeni WMI trafigi olusmaz.
 *   modprobe excalibur-wmi read_config=1   # yukleme aninda bir kez
 *   modprobe excalibur-wmi read_config=2   # yalniz attribute okundukca (30 sn cache)
 * Sonuc sysfs'te salt-okuma 'board_id' ve 'power_mode' attribute'lari olarak
 * gorunur. Hicbir SET (0xFB00) yolu, hicbir ECWT cagrisi yoktur.
 *
 * GUVENLI YAZMA TASARIMI (varsayilan KAPALI — opt-in, tek atis, kill switch):
 *   Iki bagimsiz kapi vardir; ikisi de varsayilan 0'dir ve calisma aninda
 *   yazilabilir (kill switch):
 *     /sys/module/excalibur_wmi/parameters/power_write  (0/1/2)
 *     /sys/module/excalibur_wmi/parameters/rgb_write    (0/1/2)
 *   0 = kapali (HICBIR SET gonderilmez, store -EPERM doner)
 *   1 = TEK ATIS: gecerli ilk yazma istegi kapıyı tuketir ve otomatik 0'a
 *       cevirir (basarili ya da basarisiz; ikinci bir komut icin yeniden
 *       arm edilmelidir). Gecersiz girdi kapıyı tuketmez ve WMI'ya gitmez.
 *   2 = oturum: root 0 yazana kadar (kill switch) izin verir.
 *
 *   VARSAYILANLAR (2027-01-01 kullanici karari): power_write = 2 ve
 *   rgb_write = 2 (ikisi de oturum olarak ACIK; kutu acilinca calisir).
 *   Yazma yine whitelist + dogrulama + kill switch altindadir; `echo 0`
 *   parametresi aninda durdurur, `echo 1` tek atis yapar.
 *   Her iki kapi da yukleme aninda modprobe ile verilebilir veya root
 *   tarafindan sysfs parametresine yazilarak (echo 1, parametreler 0644)
 *   runtime'da arm edilir. Yazma attribute'lari modul yuklenirken her zaman
 *   ayni izinle olusturulur (power_mode 0644, rgb_commit 0200); erisim karari
 *   izinle degil, store icindeki kapi kontroluyle verilir (kapi 0 ise root
 *   dahil herkes -EPERM alir). 7.4 kernel sysfs'i 0666 iznini reddedip WARN
 *   urettigi icin dunya-yazilabilir izin KULLANILMAZ. Normal kullanici GUI'nin
 *   yazabilmesi icin yonetici udev kuraliyla (chgrp/chmod) grup izni verebilir
 *   (bkz. docs/safe-write-design.md).
 *
 *   power_mode store: 0/1/2 -> TEK SET 0x0300 (ECWT(APMD) + NPCF guc
 *   tablolari + Notify). Fan register'larina dokunmaz. Yazma sonrasi deger
 *   geri okunarak dogrulanir; firmware reddederse (GWSS=0x10) veya geri okuma
 *   tutmazsa -EIO doner ve surucu degeri "bilinmiyor" isaretler (yanlis bir
 *   mod gostermez). Geri donus: kapiyi tekrar arm edip eski modu yazmak
 *   (veya Windows/firmware varsayilanina donmek).
 *
 *   rgb_commit store: "zone mode brightness r g b" -> tek LED SET
 *   (a0=0xFB00, a1=0x0100, a2=zone, a3=LEDData32). Whitelist dogrulamasi
 *   WMI'dan ONCE yapilir (brightness 0..2: DSDT Switch yalniz bu üc degeri
 *   isler; 3..15 LKBL'yi guncellemez). RGB geri okuma protokolu YOKTUR/WQAA
 *   GET 0x0100 dali bu BIOS'ta yok; bu
 *   yuzden surucu LED durumu hakkinda iddia etmez ve LED class kaydi acmaz
 *   (suspend/resume'un kendiliginden yazma tetiklemesi riski yoktur).
 *   Geri donus: kapiyi arm edip "zone 0 ... " (effect Off) gonder veya
 *   Windows/power-cycle ile eski duruma don. Otomatik geri yazma YOKTUR;
 *   her basarisizlikta kullaniciya acikca raporlanir.
 *
 *   Her iki yazma yolu da probe() sirasinda HICBIR WMI cagrisi yapmaz ve
 *   ayni d->lock ile serilestirilir. Ayrinti ve basarisizlik senaryolari:
 *   docs/safe-write-design.md.
 *
 * KAPSAM DISI (DSDT ile dogrulandi):
 *   * GET/SET 0x0206: bu BIOS'ta dal YOK; okunsa a2 = 0 doner ve "firmware
 *     kontrol ediyor" diye yanlis okunurdu.
 *   * SET 0x0205 (fan duty): dal BOS — manual fan kontrolu bu BIOS'ta yok.
 *   * SET 0x0300 (guc modu yazma): dal var; bu surucu YALNIZCA power_write
 *     kapisi acikken ve yukaridaki tek-atis/kill-switch kurallariyla yazar.
 *   * 0x0205'te a2 sabittir (1) ve 0 gecerli bir model kodu olmadigi icin
 *     basarisiz okuma yanlis bir iddia uretemez; bu yuzden "firmware'in beyan
 *     ettigi profil" olarak okunur, donanim yoklamasi degil.
 *
 * hwmon eslemesi (read-only):
 *   temp1_input = a2 * 1000 (CPU, milidegree)   fan1_input = a4 (CPU fan, RPM)
 *   temp2_input = a3 * 1000 (GPU, milidegree)   fan2_input = a5 (GPU fan, RPM)
 *   a6 (keyboard state) hwmon'a EXPOSE EDILMEZ.
 *
 * NOT (fan birimi): a4/a5 firmware'de fan hizi (FS1/FS2) olarak uretilir ve gozlenen
 * degerler makul RPM araligindadir; ancak bagimsiz fiziksel dogrulama YAPILMAMISTIR
 * -> "LIKELY RPM". Saha dogrulamasi sonrasi gerekirse olcek ayarlanir.
 */

#include <linux/module.h>
#include <linux/kernel.h>
#include <linux/kstrtox.h>
#include <linux/slab.h>
#include <linux/mutex.h>
#include <linux/jiffies.h>
#include <linux/errno.h>
#include <linux/types.h>
#include <linux/device.h>
#include <linux/hwmon.h>
#include <linux/sysfs.h>
#include <linux/wmi.h>

#define EXC_GUID	"644C5791-B7B0-4123-A90B-E93876E0DAAD"
#define EXC_INSTANCE	0
#define EXC_TTL_MS	1000	/* cache freshness window */
#define EXC_RESP_LEN	32

#define EXC_CODE_BOARD	0x0205	/* GET: a2 = kart/model kodu */
#define EXC_CODE_POWER	0x0300	/* GET: a2 = EC guc modu (APMD) */
#define EXC_CFG_TTL_MS	30000	/* yapilandirma GET cache penceresi */

/*
 * Salt-okunur yapilandirma GET'leri (0x0205 kart kimligi, 0x0300 EC guc modu).
 * 0 = kapali, 1 = yukleme aninda bir kez, 2 = periyodik (30 sn). Her ikisi de
 * GET'tir; EC'ye yazmaz (DSDT ile dogrulandi) ve bu makinede canli test edildi.
 * Varsayilan 2 = acik; guncel guc modu arayuzde gorunur. Calisma aninda
 * yazilabilir: `echo 0` aninda kill switch.
 */
static int read_config = 2;
module_param(read_config, int, 0644);
MODULE_PARM_DESC(read_config,
	"Read-only GET 0x0205/0x0300: 0=off, 1=once at load, 2=periodic (default). "
	"Writable at runtime; echo 0 into it stops them immediately");

/*
 * YAZMA KAPILARI (bagimsiz). Ikisi de varsayilan OTURUM (2) = acik (kullanici
 * karari 2027-01-01). Yazma yine whitelist + dogrulama altinda ve `echo 0`
 * aninda kill switch'tir; 1 = tek atis (ilk gecerli yazma kapıyı tuketir).
 * Calisma aninda yazilabilir.
 */
static int power_write = 2;
module_param(power_write, int, 0644);
MODULE_PARM_DESC(power_write,
	"SET 0x0300 power-mode gate: 0=off, 1=single-shot (one write, then "
	"auto-disarm), 2=session (default: enabled). Runtime kill switch: echo 0");

static int rgb_write = 2;
module_param(rgb_write, int, 0644);
MODULE_PARM_DESC(rgb_write,
	"SET 0xFB00/0x0100 RGB LED gate: 0=off, 1=single-shot, 2=session "
	"(default: session = enabled). Runtime kill switch: echo 0");

struct excalibur_data {
	struct wmi_device *wdev;
	struct mutex lock;	/* serilestirir: cache + WMI set + query + parse + cache */
	unsigned long last_update;	/* jiffies */
	bool valid;
	u16 cpu_temp;		/* a2 : CPU sicaklik (C, EC RTMP)  */
	u16 gpu_temp;		/* a3 : GPU sicaklik (C, EC VGAT)  */
	u16 cpu_fan;		/* a4 : CPU fan tach (LIKELY RPM)  */
	u16 gpu_fan;		/* a5 : GPU fan tach (LIKELY RPM)  */
	u8 kbd_level;		/* a6 : klavye arka isik duzeyi (LKCL eslemesi) */

	/* Opsiyonel yapilandirma okumalari (read_config > 0 iken doldurulur) */
	unsigned long cfg_next;		/* jiffies: sonraki denemeye izin verilen an */
	int cfg_last_error;		/* son denemenin sonucu (0 = basarili) */
	bool cfg_shot;			/* mod 1: yukleme anindaki okuma yapildi */
	bool board_valid;
	bool power_valid;
	u32 cfg_errors;		/* basarisiz GET sayaci (teshis) */
	u8 board_id;		/* GET 0x205 a2 : kart/model kodu */
	u8 power_mode;		/* GET 0x300 a2 : EC guc modu (APMD) */

	/* Son basarili RGB komutu (yalnizca teshis; donanim durumu DEGILDIR). */
	bool rgb_valid;
	u32 rgb_last;
};

/*
 * Kapi kontrolu (cagri sirasinda d->lock tutulmalidir). Kapaliysa false.
 * Mod 1 ise geçerli istek kapıyı ANINDA tuketir: ayni arm ile ikinci bir
 * SET gonderilemez (basarili da olsa basarisiz da olsa tek atis).
 */
static bool exc_gate_take_locked(int *gate)
{
	int g = READ_ONCE(*gate);

	if (g == 1) {
		/* Tek atis: bu istek kapıyı tuketir (basarili/basarisiz). */
		WRITE_ONCE(*gate, 0);
		return true;
	}
	/* 2 = oturum; diger tum degerler (0, negatif, taninmayan) KAPALI. */
	return g == 2;
}

static inline u16 exc_le16(const u8 *p)
{
	return (u16)p[0] | ((u16)p[1] << 8);
}

/*
 * Tek GET 0x200: okuma dalini tetikler. out.data kernel tarafindan AYRILIR
 * (caller-alloc degil); bu yuzden out.data uzerinden okunur ve her yolda kfree edilir.
 */
static int excalibur_get_telemetry(struct wmi_device *wdev, struct excalibur_data *d)
{
	u8 req[EXC_RESP_LEN] = { 0 };
	struct wmi_buffer in = { .length = sizeof(req), .data = req };
	struct wmi_buffer out = { 0 };
	int ret;
	const u8 *p;

	/* a0 = 0xFA00 (GET) ; a1 = 0x0200 ; kalan 0 (little-endian) */
	req[0] = 0x00;  req[1] = 0xFA;
	req[2] = 0x00;  req[3] = 0x02;

	ret = wmidev_set_block(wdev, EXC_INSTANCE, &in);
	if (ret < 0) {
		dev_err_ratelimited(&wdev->dev, "set_block(GET 0x200) failed: %d\n", ret);
		return ret;
	}

	ret = wmidev_query_block(wdev, EXC_INSTANCE, &out, EXC_RESP_LEN);
	if (ret < 0) {
		dev_err_ratelimited(&wdev->dev, "query_block failed: %d\n", ret);
		return ret;
	}

	if (!out.data || out.length < EXC_RESP_LEN) {
		dev_err_ratelimited(&wdev->dev,
				    "invalid response (data=%p len=%zu)\n",
				    out.data, out.length);
		kfree(out.data);
		return -ENODATA;
	}

	p = out.data;
	d->cpu_temp = exc_le16(p + 4);		/* a2 (u32 alan; deger < 65536) */
	d->gpu_temp = exc_le16(p + 8);		/* a3 */
	d->cpu_fan  = exc_le16(p + 12);		/* a4 */
	d->gpu_fan  = exc_le16(p + 16);		/* a5 */
	/* a6 = klavye arka isik duzeyi (DSDT: LKCL 0->1, 1->2, 2->0). */
	d->kbd_level = p[20];

	kfree(out.data);
	return 0;
}

/*
 * Tek GET komutu gonderir ve 32 byte yaniti out'a kopyalar.
 * Yalnizca GET (a0 = 0xFA00); SET (0xFB00) yolu bu surucude YOKTUR.
 */
static int excalibur_get(struct wmi_device *wdev, u16 code, u8 *out)
{
	u8 req[EXC_RESP_LEN] = { 0 };
	struct wmi_buffer in = { .length = sizeof(req), .data = req };
	struct wmi_buffer wout = { 0 };
	int ret;

	req[0] = 0x00;			/* a0 = 0xFA00 : GET (little-endian) */
	req[1] = 0xFA;
	req[2] = code & 0xFF;		/* a1 = code (little-endian) */
	req[3] = code >> 8;

	ret = wmidev_set_block(wdev, EXC_INSTANCE, &in);
	if (ret < 0) {
		dev_err_ratelimited(&wdev->dev, "set_block(GET 0x%04x) failed: %d\n",
				    code, ret);
		return ret;
	}

	ret = wmidev_query_block(wdev, EXC_INSTANCE, &wout, EXC_RESP_LEN);
	if (ret < 0) {
		dev_err_ratelimited(&wdev->dev, "query_block(0x%04x) failed: %d\n",
				    code, ret);
		return ret;
	}

	if (!wout.data || wout.length < EXC_RESP_LEN) {
		dev_err_ratelimited(&wdev->dev, "invalid response for 0x%04x\n", code);
		kfree(wout.data);
		return -ENODATA;
	}

	memcpy(out, wout.data, EXC_RESP_LEN);
	kfree(wout.data);
	return 0;
}

/*
 * Iki yapilandirma GET'ini sirayla gonderir. Alanlar bagimsizdir: biri
 * basarisiz olursa digeri yine de saklanir; donus degeri son hatadir.
 */
static int excalibur_read_config(struct excalibur_data *d)
{
	u8 buf[EXC_RESP_LEN];
	int ret, err = 0;

	lockdep_assert_held(&d->lock);

	ret = excalibur_get(d->wdev, EXC_CODE_BOARD, buf);
	if (ret) {
		d->cfg_errors++;
		err = ret;
	} else {
		d->board_id = buf[4];	/* a2 (offset 4, little-endian u32 alan) */
		d->board_valid = true;
	}

	ret = excalibur_get(d->wdev, EXC_CODE_POWER, buf);
	if (ret) {
		d->cfg_errors++;
		if (!err)
			err = ret;
	} else {
		d->power_mode = buf[4];	/* a2 */
		d->power_valid = true;
	}

	return err;
}

/*
 * Kart kodunu gerektigi kadar okur. read_config=0 iken HIC WMI trafigi uretmez
 * (-EOPNOTSUPP); mod 1'de yukleme aninda okunan deger kalici olarak kullanilir.
 *
 * Basarili da olsa basarisiz da olsa bir sonraki denemeyi EXC_CFG_TTL_MS kadar
 * erteler: aksi halde GUI'nin saniyede bir okudugu attribute, hata durumunda
 * saniyede bir WMI denemesi demek olurdu.
 * Cagri sirasinda d->lock tutulmalidir.
 */
static int excalibur_ensure_config(struct excalibur_data *d)
{
	int mode, ret;

	lockdep_assert_held(&d->lock);

	/* Modu bir kez oku: parametre calisma aninda degisebilir, karar tek
	 * deger uzerinden verilsin. */
	mode = READ_ONCE(read_config);

	if (mode <= 0)
		return -EOPNOTSUPP;

	/* Mod 1 (tek atis): yukleme aninda alinan degerler kalici olarak gecerli. */
	if (mode == 1 && d->cfg_shot)
		return 0;

	if (time_before(jiffies, d->cfg_next))
		return d->cfg_last_error;

	d->cfg_shot = true;
	ret = excalibur_read_config(d);
	d->cfg_last_error = ret;
	d->cfg_next = jiffies + msecs_to_jiffies(EXC_CFG_TTL_MS);
	return ret;
}

static ssize_t board_id_show(struct device *dev, struct device_attribute *attr,
			     char *buf)
{
	struct excalibur_data *d = dev_get_drvdata(dev);
	int ret;

	if (!d)
		return -ENODEV;

	mutex_lock(&d->lock);
	if (READ_ONCE(read_config) <= 0)
		ret = d->board_valid ? 0 : -EOPNOTSUPP;
	else
		ret = excalibur_ensure_config(d);
	if (!ret)
		ret = d->board_valid ? sysfs_emit(buf, "%u\n", d->board_id)
				     : -ENODATA;
	mutex_unlock(&d->lock);
	return ret;
}
static DEVICE_ATTR_RO(board_id);

/* --- RGB LED (SET 0xFB00 / a1=0x0100) — whitelist + gonderim ------------- */

#define EXC_ZONE_ALL		0
#define EXC_ZONE_ZONE_C		3
#define EXC_ZONE_ZONE_B		4
#define EXC_ZONE_ZONE_A		5
#define EXC_ZONE_KEYBOARD	6
#define EXC_ZONE_TRUNK		7
#define EXC_ZONE_LOGO		8

#define EXC_MODE_OFF		0
#define EXC_MODE_STATIC		1
#define EXC_MODE_BREATHING	3
#define EXC_MODE_COLORFUL	6
#define EXC_MODE_AMBILIGHT	7

static bool exc_zone_valid(unsigned int zone)
{
	switch (zone) {
	case EXC_ZONE_ALL:
	case EXC_ZONE_ZONE_C:
	case EXC_ZONE_ZONE_B:
	case EXC_ZONE_ZONE_A:
	case EXC_ZONE_KEYBOARD:
	case EXC_ZONE_TRUNK:
	case EXC_ZONE_LOGO:
		return true;
	default:
		return false;
	}
}

static bool exc_mode_valid(unsigned int mode)
{
	switch (mode) {
	case EXC_MODE_OFF:
	case EXC_MODE_STATIC:
	case EXC_MODE_BREATHING:
	case EXC_MODE_COLORFUL:
	case EXC_MODE_AMBILIGHT:
		return true;
	default:
		return false;
	}
}

/*
 * Tek LED SET cagrisi (cagri sirasinda d->lock tutulmalidir).
 * LEDData32: [mode:4 bit28-31][brightness:4 bit24-27][R:8][G:8][B:8]
 * Istek: a0=0xFB00, a1=0x0100, a2=zone (u32 LE, offset 4), a3=data (offset 8).
 * LED durumu geri OKUNAMAZ (protokol dogrulanmamis); bu yuzden burada yalnizca
 * SET'in kendisi ve firmware akisina sadakat icin query yapilir.
 */
static int excalibur_set_rgb(struct excalibur_data *d, unsigned int zone,
			     unsigned int mode, unsigned int brightness,
			     unsigned int r, unsigned int g, unsigned int b)
{
	u8 req[EXC_RESP_LEN] = { 0 };
	struct wmi_buffer in = { .length = sizeof(req), .data = req };
	struct wmi_buffer out = { 0 };
	u32 data;
	int ret;

	lockdep_assert_held(&d->lock);

	/*
	 * DSDT (SET 0xFB00 / a1=0x0100): the brightness nibble goes through a
	 * Switch with ONLY three cases (0->LKBL=2, 1->LKBL=0, 2->LKBL=1). Any
	 * other nibble matches nothing and leaves LKBL unwritten (stale), so
	 * only the vendor's verified 0..2 levels are accepted.
	 */
	if (!exc_zone_valid(zone) || !exc_mode_valid(mode) ||
	    brightness > 2 || r > 255 || g > 255 || b > 255)
		return -EINVAL;

	data = ((u32)(mode & 0xf) << 28) |
	       ((u32)(brightness & 0xf) << 24) |
	       ((u32)r << 16) | ((u32)g << 8) | (u32)b;

	req[0] = 0x00;			/* a0 = 0xFB00 : SET (LE) */
	req[1] = 0xFB;
	req[2] = 0x00;			/* a1 = 0x0100 (LE) */
	req[3] = 0x01;
	req[4] = (u8)(zone & 0xff);	/* a2 = zone (u32 LE; ust baytlar 0) */
	req[8]  = data & 0xff;		/* a3 = LEDData32 (LE) */
	req[9]  = (data >> 8) & 0xff;
	req[10] = (data >> 16) & 0xff;
	req[11] = (data >> 24) & 0xff;

	ret = wmidev_set_block(d->wdev, EXC_INSTANCE, &in);
	if (ret < 0) {
		dev_err_ratelimited(&d->wdev->dev,
				    "set_block(RGB zone %u) failed: %d\n",
				    zone, ret);
		return ret;
	}

	/* Firmware akisina sadakat: ayni data block'unu yeniden queryle. Bu bir
	 * geri okuma degildir; yanit icerigi yok sayilir. Hata olursa SET'in
	 * uygulanip uygulanmadigi bilinemez -> basarisizlik olarak raporla. */
	ret = wmidev_query_block(d->wdev, EXC_INSTANCE, &out, EXC_RESP_LEN);
	kfree(out.data);
	if (ret < 0) {
		dev_warn_ratelimited(&d->wdev->dev,
				     "query_block(RGB zone %u) failed: %d (state unknown)\n",
				     zone, ret);
		return ret;
	}

	d->rgb_last = data;
	d->rgb_valid = true;
	return 0;
}

/*
 * SET 0x0300: guc modunu yazar (a2 = 0/1/2). DSDT'de dali vardir:
 * ECWT(APMD) + NPCF guc tablolari + Notify(NPCF, IETM). Fan register'larina
 * DOKUNMAZ. Cagri sirasinda d->lock tutulmalidir.
 */
static int excalibur_set_power(struct excalibur_data *d, u8 mode)
{
	u8 req[EXC_RESP_LEN] = { 0 };
	u8 chk[EXC_RESP_LEN];
	struct wmi_buffer in = { .length = sizeof(req), .data = req };
	struct wmi_buffer out = { 0 };
	int ret;

	lockdep_assert_held(&d->lock);

	req[0] = 0x00;			/* a0 = 0xFB00 : SET (little-endian) */
	req[1] = 0xFB;
	req[2] = 0x00;			/* a1 = 0x0300 */
	req[3] = 0x03;
	req[4] = mode;			/* a2 = guc modu (u32 alan) */

	ret = wmidev_set_block(d->wdev, EXC_INSTANCE, &in);
	if (ret < 0) {
		dev_err_ratelimited(&d->wdev->dev, "set_block(SET 0x0300) failed: %d\n",
				    ret);
		return ret;
	}

	/* Islemeyi ACPI tarafinda tamamla ve firmware hata bayragini oku:
	 * GWSS == 0x10 ise WQAA, DAT0 = 0x1000 yazar. */
	ret = wmidev_query_block(d->wdev, EXC_INSTANCE, &out, EXC_RESP_LEN);
	if (ret < 0) {
		dev_err_ratelimited(&d->wdev->dev, "query_block(SET 0x0300) failed: %d\n",
				    ret);
		return ret;
	}
	if (!out.data || out.length < EXC_RESP_LEN) {
		kfree(out.data);
		return -ENODATA;
	}
	{
		const u8 *p = out.data;

		if ((p[0] | ((u16)p[1] << 8)) == 0x1000) {
			kfree(out.data);
			dev_warn(&d->wdev->dev,
				 "SET 0x0300 rejected by firmware (GWSS=0x10)\n");
			return -EIO;
		}
	}
	kfree(out.data);

	/* Yazmanin gercekten uygulandigini okuyarak dogrula. */
	ret = excalibur_get(d->wdev, EXC_CODE_POWER, chk);
	if (ret) {
		d->cfg_errors++;
		/* SET gitti ama durum okunamadi: eski cache artik guvenilir degil. */
		d->power_valid = false;
		return ret;
	}
	if (chk[4] != mode) {
		dev_warn(&d->wdev->dev,
			 "SET 0x0300 ok but readback %u != %u\n", chk[4], mode);
		/* Firmware'in dondurdugu gercek degeri goster, uydurma. */
		if (chk[4] <= 2) {
			d->power_mode = chk[4];
			d->power_valid = true;
		} else {
			d->power_valid = false;
		}
		return -EIO;
	}

	d->power_mode = chk[4];
	d->power_valid = true;
	d->cfg_next = jiffies + msecs_to_jiffies(EXC_CFG_TTL_MS);
	return 0;
}

/*
 * EC guc modu (APMD). Okuma her zaman; yazma yalnizca power_write=1 iken.
 * Bu degeri Linux'ta baska bir sey belirlemez: EC'de hangi deger duruyorsa
 * (son Windows oturumu veya firmware varsayilani) onu gosterir.
 */
static ssize_t power_mode_show(struct device *dev, struct device_attribute *attr,
			       char *buf)
{
	struct excalibur_data *d = dev_get_drvdata(dev);
	int ret;

	if (!d)
		return -ENODEV;

	mutex_lock(&d->lock);
	if (READ_ONCE(read_config) <= 0)
		ret = d->power_valid ? 0 : -EOPNOTSUPP;
	else
		ret = excalibur_ensure_config(d);
	if (!ret)
		ret = d->power_valid ? sysfs_emit(buf, "%u\n", d->power_mode)
				     : -ENODATA;
	mutex_unlock(&d->lock);
	return ret;
}

static ssize_t power_mode_store(struct device *dev, struct device_attribute *attr,
				const char *buf, size_t count)
{
	struct excalibur_data *d = dev_get_drvdata(dev);
	unsigned int mode;
	int ret, old;

	if (!d)
		return -ENODEV;

	/* Gecersiz deger: kapiyi tuketmeden, WMI'ya gitmeden reddet. */
	if (kstrtouint(buf, 0, &mode) || mode > 2)
		return -EINVAL;

	mutex_lock(&d->lock);
	if (!exc_gate_take_locked(&power_write)) {
		mutex_unlock(&d->lock);
		return -EPERM;
	}
	old = d->power_valid ? d->power_mode : -1;
	ret = excalibur_set_power(d, (u8)mode);
	mutex_unlock(&d->lock);

	if (ret) {
		dev_warn(&d->wdev->dev,
			 "SET 0x0300 mode %u failed (%d); check/restore manually\n",
			 mode, ret);
		return ret;
	}

	dev_info(&d->wdev->dev, "power mode %d -> %u (SET 0x0300, verified)\n",
		 old, mode);
	return count;
}
static DEVICE_ATTR_RW(power_mode);

/* rgb_commit: "zone mode brightness r g b" (tek satir, whitelist dogrulamali). */
static ssize_t rgb_commit_store(struct device *dev, struct device_attribute *attr,
				const char *buf, size_t count)
{
	struct excalibur_data *d = dev_get_drvdata(dev);
	unsigned int zone, mode, brightness, r, g, b;
	int ret;

	if (!d)
		return -ENODEV;

	if (sscanf(buf, "%u %u %u %u %u %u", &zone, &mode, &brightness,
		   &r, &g, &b) != 6)
		return -EINVAL;
	/*
	 * DSDT (SET 0xFB00 / a1=0x0100): the brightness nibble goes through a
	 * Switch with ONLY three cases (0->LKBL=2, 1->LKBL=0, 2->LKBL=1). Any
	 * other nibble matches nothing and leaves LKBL unwritten (stale), so
	 * only the vendor's verified 0..2 levels are accepted.
	 */
	if (!exc_zone_valid(zone) || !exc_mode_valid(mode) ||
	    brightness > 2 || r > 255 || g > 255 || b > 255)
		return -EINVAL;

	mutex_lock(&d->lock);
	if (!exc_gate_take_locked(&rgb_write)) {
		mutex_unlock(&d->lock);
		return -EPERM;
	}
	ret = excalibur_set_rgb(d, zone, mode, brightness, r, g, b);
	mutex_unlock(&d->lock);

	if (ret) {
		dev_warn(&d->wdev->dev,
			 "RGB SET zone %u failed (%d); state unknown, no auto-restore\n",
			 zone, ret);
		return ret;
	}
	return count;
}
static DEVICE_ATTR_WO(rgb_commit);

static ssize_t power_gate_show(struct device *dev, struct device_attribute *attr,
			       char *buf)
{
	return sysfs_emit(buf, "%d\n", READ_ONCE(power_write));
}
static DEVICE_ATTR_RO(power_gate);

static ssize_t rgb_gate_show(struct device *dev, struct device_attribute *attr,
			     char *buf)
{
	return sysfs_emit(buf, "%d\n", READ_ONCE(rgb_write));
}
static DEVICE_ATTR_RO(rgb_gate);

/* Basarisiz GET sayaci: 0 beklenir; artiyorsa okuma saglikli degil. */
static ssize_t cfg_errors_show(struct device *dev, struct device_attribute *attr,
			       char *buf)
{
	struct excalibur_data *d = dev_get_drvdata(dev);
	u32 errors;

	if (!d)
		return -ENODEV;

	mutex_lock(&d->lock);
	errors = d->cfg_errors;
	mutex_unlock(&d->lock);
	return sysfs_emit(buf, "%u\n", errors);
}
static DEVICE_ATTR_RO(cfg_errors);

/*
 * Klavye arka isik duzeyi (GET 0x0200 yanitinin a6 alani; DSDT LKCL eslemesi:
 * 0->1, 1->2, 2->0). Yalnizca OKUMA; Fn+Space gibi EC olaylarini yansitir.
 */
static ssize_t kbd_backlight_show(struct device *dev, struct device_attribute *attr,
				  char *buf)
{
	struct excalibur_data *d = dev_get_drvdata(dev);
	int ret = 0;

	if (!d)
		return -ENODEV;

	mutex_lock(&d->lock);
	ret = d->valid ? sysfs_emit(buf, "%u\n", d->kbd_level) : -ENODATA;
	mutex_unlock(&d->lock);
	return ret;
}
static DEVICE_ATTR_RO(kbd_backlight);

static struct attribute *excalibur_cfg_attrs[] = {
	&dev_attr_board_id.attr,
	&dev_attr_power_mode.attr,
	&dev_attr_rgb_commit.attr,
	&dev_attr_power_gate.attr,
	&dev_attr_rgb_gate.attr,
	&dev_attr_kbd_backlight.attr,
	&dev_attr_cfg_errors.attr,
	NULL
};

/*
 * Yazma attribute'lari her zaman ayni izinle olusturulur:
 *   power_mode -> 0644 (DEVICE_ATTR_RW), rgb_commit -> 0200 (DEVICE_ATTR_WO).
 * 0666 gibi dunya-yazilabilir bir izin 7.4 sysfs'inde "Invalid permissions"
 * WARN'i uretir/taint birakir; bu yuzden kullanilmaz. Guvenlik karari tamamen
 * store icindeki kapi kontrolundedir: kapi 0 iken (varsayilan / kill switch)
 * root dahil her yazma -EPERM doner ve HICBIR WMI cagrisi yapilmaz. Kapi
 * yalnizca root tarafindan (parametre 0644) acilabilir; boylece yerel bir GUI
 * yalnizca yonetici opt-in ettikten sonra yazabilir. Normal kullanici GUI
 * yazmasi icin yonetici udev kuraliyla power_mode/rgb_commit uzerine grup
 * izni (or. chgrp users + chmod 0660) ekleyebilir; kapali kapida bu yine
 * -EPERM alir.
 */
static const struct attribute_group excalibur_cfg_group = {
	.attrs = excalibur_cfg_attrs,
};

/* Cagri sirasinda d->lock tutulmalidir. */
static int excalibur_update(struct excalibur_data *d)
{
	int ret;

	lockdep_assert_held(&d->lock);

	if (d->valid &&
	    time_before(jiffies, d->last_update + msecs_to_jiffies(EXC_TTL_MS)))
		return 0;			/* cache taze */

	ret = excalibur_get_telemetry(d->wdev, d);
	if (ret) {
		/* Refresh basarisiz: onceki gecerli veri varsa son iyi degeri kullan
		 * (stale-on-error). Ilk okumada gecerli veri yoksa hatayi dondur. */
		return d->valid ? 0 : ret;
	}

	d->last_update = jiffies;
	d->valid = true;
	return 0;
}

static umode_t excalibur_is_visible(const void *drvdata,
				    enum hwmon_sensor_types type,
				    u32 attr, int channel)
{
	/* Yalnizca sicaklik ve fan; hepsi SALT-OKUMA. */
	if (type == hwmon_temp || type == hwmon_fan)
		return 0444;
	return 0;
}

static int excalibur_read(struct device *dev, enum hwmon_sensor_types type,
			  u32 attr, int channel, long *val)
{
	struct excalibur_data *d = dev_get_drvdata(dev);
	int ret;

	mutex_lock(&d->lock);

	ret = excalibur_update(d);
	if (!ret) {
		if (type == hwmon_temp && attr == hwmon_temp_input) {
			*val = (long)(channel == 0 ? d->cpu_temp : d->gpu_temp) * 1000;
		} else if (type == hwmon_fan && attr == hwmon_fan_input) {
			*val = channel == 0 ? d->cpu_fan : d->gpu_fan;
		} else {
			ret = -EOPNOTSUPP;
		}
	}

	mutex_unlock(&d->lock);
	return ret;
}

static int excalibur_read_string(struct device *dev, enum hwmon_sensor_types type,
				 u32 attr, int channel, const char **str)
{
	if (type == hwmon_temp && attr == hwmon_temp_label) {
		*str = channel == 0 ? "CPU" : "GPU";
		return 0;
	}
	if (type == hwmon_fan && attr == hwmon_fan_label) {
		*str = channel == 0 ? "CPU Fan" : "GPU Fan";
		return 0;
	}
	return -EOPNOTSUPP;
}

static const struct hwmon_ops excalibur_hwmon_ops = {
	.is_visible = excalibur_is_visible,
	.read = excalibur_read,
	.read_string = excalibur_read_string,
	/* .write = NULL : SALT-OKUMA (writable attribute yok) */
};

static const struct hwmon_channel_info * const excalibur_hwmon_info[] = {
	HWMON_CHANNEL_INFO(temp,
			   HWMON_T_INPUT | HWMON_T_LABEL,	/* temp1 = CPU */
			   HWMON_T_INPUT | HWMON_T_LABEL),	/* temp2 = GPU */
	HWMON_CHANNEL_INFO(fan,
			   HWMON_F_INPUT | HWMON_F_LABEL,	/* fan1 = CPU fan */
			   HWMON_F_INPUT | HWMON_F_LABEL),	/* fan2 = GPU fan */
	NULL
};

static const struct hwmon_chip_info excalibur_chip_info = {
	.ops = &excalibur_hwmon_ops,
	.info = excalibur_hwmon_info,
};

static int excalibur_probe(struct wmi_device *wdev, const void *context)
{
	struct excalibur_data *d;
	struct device *hwmon;
	int ret, board, power;

	d = devm_kzalloc(&wdev->dev, sizeof(*d), GFP_KERNEL);
	if (!d)
		return -ENOMEM;

	mutex_init(&d->lock);
	d->wdev = wdev;
	d->valid = false;
	d->cfg_next = jiffies;	/* ilk yapilandirma denemesine hemen izin ver */

	dev_set_drvdata(&wdev->dev, d);

	hwmon = devm_hwmon_device_register_with_info(&wdev->dev, "excalibur_g870",
						     d, &excalibur_chip_info, NULL);
	if (IS_ERR(hwmon)) {
		dev_err(&wdev->dev, "hwmon register failed: %ld\n", PTR_ERR(hwmon));
		return PTR_ERR(hwmon);
	}

	ret = devm_device_add_group(&wdev->dev, &excalibur_cfg_group);
	if (ret) {
		dev_err(&wdev->dev, "sysfs config group add failed: %d\n", ret);
		return ret;
	}

	/*
	 * read_config >= 1: kart kodunu ilk okumayi yukleme aninda yap ve dmesg'e
	 * yaz. Boylece kullanici "tek atis" (1) ile once sonucu gorur, ancak
	 * saglikli oldugundan emin olduktan sonra periyodik (2) moda gecer.
	 */
	if (read_config >= 1) {
		mutex_lock(&d->lock);
		ret = excalibur_ensure_config(d);
		board = d->board_valid ? d->board_id : -1;
		power = d->power_valid ? d->power_mode : -1;
		mutex_unlock(&d->lock);
		if (ret)
			dev_warn(&wdev->dev,
				 "optional config GET failed: %d (cfg_errors=%u)\n",
				 ret, d->cfg_errors);
		dev_info(&wdev->dev,
			 "optional config: board_id=%d power_mode=%d\n",
			 board, power);
	}

	dev_info(&wdev->dev,
		 "probe ok; hwmon 'excalibur_g870' registered (read_config=%d, "
		 "power_write=%d, rgb_write=%d)\n",
		 read_config, power_write, rgb_write);
	return 0;
}

static const struct wmi_device_id excalibur_wmi_ids[] = {
	{ .guid_string = EXC_GUID },
	{ }
};
MODULE_DEVICE_TABLE(wmi, excalibur_wmi_ids);

static struct wmi_driver excalibur_wmi_driver = {
	.driver = {
		.name = "excalibur-wmi",
	},
	.id_table = excalibur_wmi_ids,
	.probe = excalibur_probe,
	/* devm_* kaynaklari otomatik serbest birakilir; manuel cleanup gerekmez */
};
module_wmi_driver(excalibur_wmi_driver);

MODULE_LICENSE("GPL");
MODULE_DESCRIPTION("EXCALIBUR G870 hwmon driver (read-only telemetry; opt-in safe power-mode and RGB writes)");
MODULE_AUTHOR("controlcenter analysis");
