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
 * YAZMA YOLU (power_write=1, varsayilan KAPALI): 'power_mode' attribute'una
 * 0/1/2 yazmak tek bir SET 0x0300 gonderir (ECWT(APMD) + NPCF guc tablolari +
 * Notify). Fan register'larina dokunmaz; yazma sonrasi deger geri okunarak
 * dogrulanir ve firmware reddederse (GWSS=0x10) -EIO doner. Kapi kapaliyken
 * store -EPERM ile reddedilir.
 *
 * KAPSAM DISI (DSDT ile dogrulandi):
 *   * GET/SET 0x0206: bu BIOS'ta dal YOK; okunsa a2 = 0 doner ve "firmware
 *     kontrol ediyor" diye yanlis okunurdu.
 *   * SET 0x0205 (fan duty): dal BOS — manual fan kontrolu bu BIOS'ta yok.
 *   * SET 0x0300 (guc modu yazma): dal var ama bu surucu YAZMAZ; guc modunu
 *     degistirmek bir yazma islemidir ve ayri onay ister.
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
 * Bu iki GET kodu bu makinede daha once gonderilmedigi icin varsayilan
 * KAPALIDIR. 0 = kapali, 1 = yukleme aninda bir kez, 2 = periyodik (30 sn).
 * Calisma aninda yazilabilir: `echo 0 > .../parameters/read_config` aninda
 * durdurur (kill switch).
 */
static int read_config = 0;
module_param(read_config, int, 0644);
MODULE_PARM_DESC(read_config,
	"Optional read-only GET 0x0205/0x0300: 0=off (default), 1=once at load, "
	"2=periodic. Writable at runtime; echo 0 into it stops them immediately");

/*
 * YAZMA KAPISI. Varsayilan KAPALI. Acik olmadikca power_mode attribute'una
 * yazmak -EPERM ile reddedilir; yani surucu yuklu olsa bile kazara yazma olmaz.
 * Acildiginda bile yalnizca 0..2 degerleri ve tek bir SET 0x0300 gonderilir.
 */
static bool power_write;
module_param(power_write, bool, 0444);
MODULE_PARM_DESC(power_write,
	"Allow SET 0x0300 power-mode writes (0=off, the default). Enabling it lets "
	"root change the EC power profile; there is no fan-duty write either way");

struct excalibur_data {
	struct wmi_device *wdev;
	struct mutex lock;	/* serilestirir: cache + WMI set + query + parse + cache */
	unsigned long last_update;	/* jiffies */
	bool valid;
	u16 cpu_temp;		/* a2 : CPU sicaklik (C, EC RTMP)  */
	u16 gpu_temp;		/* a3 : GPU sicaklik (C, EC VGAT)  */
	u16 cpu_fan;		/* a4 : CPU fan tach (LIKELY RPM)  */
	u16 gpu_fan;		/* a5 : GPU fan tach (LIKELY RPM)  */

	/* Opsiyonel yapilandirma okumalari (read_config > 0 iken doldurulur) */
	unsigned long cfg_next;		/* jiffies: sonraki denemeye izin verilen an */
	int cfg_last_error;		/* son denemenin sonucu (0 = basarili) */
	bool cfg_shot;			/* mod 1: yukleme anindaki okuma yapildi */
	bool board_valid;
	bool power_valid;
	u32 cfg_errors;		/* basarisiz GET sayaci (teshis) */
	u8 board_id;		/* GET 0x205 a2 : kart/model kodu */
	u8 power_mode;		/* GET 0x300 a2 : EC guc modu (APMD) */
};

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
	/* a6 (keyboard state) okunabilir ama hwmon'a expose edilmez. */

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
	ret = excalibur_ensure_config(d);
	if (!ret)
		ret = d->board_valid ? sysfs_emit(buf, "%u\n", d->board_id)
				     : -ENODATA;
	mutex_unlock(&d->lock);
	return ret;
}
static DEVICE_ATTR_RO(board_id);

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
		return ret;
	}
	if (chk[4] != mode) {
		dev_warn(&d->wdev->dev,
			 "SET 0x0300 ok but readback %u != %u\n", chk[4], mode);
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

	if (kstrtouint(buf, 0, &mode) || mode > 2)
		return -EINVAL;

	/* Yazma kapisi: varsayilan kapali, root acmadan hicbir SET gitmez. */
	if (!READ_ONCE(power_write))
		return -EPERM;

	mutex_lock(&d->lock);
	old = d->power_valid ? d->power_mode : -1;
	ret = excalibur_set_power(d, (u8)mode);
	mutex_unlock(&d->lock);

	if (ret)
		return ret;

	dev_info(&d->wdev->dev, "power mode %d -> %u (SET 0x0300, verified)\n",
		 old, mode);
	return count;
}
static DEVICE_ATTR_RW(power_mode);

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

static struct attribute *excalibur_cfg_attrs[] = {
	&dev_attr_board_id.attr,
	&dev_attr_power_mode.attr,
	&dev_attr_cfg_errors.attr,
	NULL
};

/*
 * power_mode dosyasinin izinleri yukleme anindaki power_write degerine baglidir:
 *   power_write=0 -> 0444 (yalniz okuma; VFS yazmayi reddeder)
 *   power_write=1 -> 0666 (yerel kullanici, GUI'den yazabilsin)
 * Karar root tarafindan modprobe aninda verilir; surucu sonradan kendi iznini
 * degistirmez.
 */
static umode_t excalibur_attr_visible(struct kobject *kobj, struct attribute *a,
				      int n)
{
	if (a == &dev_attr_power_mode.attr)
		return READ_ONCE(power_write) ? 0666 : 0444;
	return a->mode;
}

static const struct attribute_group excalibur_cfg_group = {
	.attrs = excalibur_cfg_attrs,
	.is_visible = excalibur_attr_visible,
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
		 "probe ok; read-only hwmon 'excalibur_g870' registered (read_config=%d)\n",
		 read_config);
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
MODULE_DESCRIPTION("Read-only hwmon driver for CASPER EXCALIBUR G870 (WMI GET 0x200, optional 0x0205)");
MODULE_AUTHOR("controlcenter analysis");
