Name:           excalibur-control-center
Version:        0.6.0
Release:        1%{?dist}
Summary:        Read-only hardware telemetry for CASPER EXCALIBUR laptops
License:        GPL-2.0-only
URL:            https://github.com/msahhf/excalibur-control-center
Source0:        %{name}-%{version}.tar.gz

# Keep the RPM set to the same single, small artifact set as the other packages:
# no auto-generated -debuginfo/-debugsource subpackages.
%global debug_package %{nil}

BuildRequires:  cmake
BuildRequires:  ninja-build
BuildRequires:  gcc-c++
BuildRequires:  qt6-qtbase-devel
BuildRequires:  qt6-qttools-devel
Requires:       qt6-qtbase
Requires:       dkms

%description
Native Qt6 desktop application showing CPU/GPU temperature and fan RPM telemetry
exposed through the Linux hwmon interface for CASPER EXCALIBUR G870 laptops.
Read-only telemetry by default (optional gated writes); never requires root.

%package dkms
Summary:        excalibur-wmi hwmon driver sources (read-only by default, DKMS)
Requires:       dkms
Requires:       %{name} = %{version}-%{release}
%description dkms
DKMS sources for the excalibur-wmi hwmon kernel module (read-only telemetry by default). The dkms
framework builds the module for each installed kernel. Requires the 7.2.x kernel
WMI API (wmidev_set_block/query_block).

%prep
%autosetup -n %{name}-%{version}

%build
cmake -S gui -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX=%{_prefix}
cmake --build build

%install
DESTDIR=%{buildroot} cmake --install build
mkdir -p %{buildroot}/usr/src/excalibur-wmi-%{version}
install -m644 driver/dkms.conf driver/Makefile analysis/phase3/excalibur-wmi.c LICENSE \
    %{buildroot}/usr/src/excalibur-wmi-%{version}/
install -Dm644 driver/70-excalibur-wmi.rules \
    %{buildroot}%{_udevrulesdir}/70-excalibur-wmi.rules

%post dkms
for kver in $(ls /lib/modules 2>/dev/null); do
  dkms add -m excalibur-wmi -v %{version} >/dev/null 2>&1 || true
  dkms build -m excalibur-wmi -v %{version} -k "$kver" >/dev/null 2>&1 || true
  dkms install -m excalibur-wmi -v %{version} -k "$kver" >/dev/null 2>&1 || true
done

%preun dkms
if [ "$1" = 0 ]; then
  dkms remove -m excalibur-wmi -v %{version} --all >/dev/null 2>&1 || true
fi

%files
%{_bindir}/excalibur-control-center
%{_datadir}/applications/excalibur-control-center.desktop
%{_datadir}/icons/hicolor/*/apps/excalibur-control-center.*
%{_datadir}/metainfo/excalibur-control-center.metainfo.xml
%license LICENSE

%files dkms
/usr/src/excalibur-wmi-%{version}
%{_udevrulesdir}/70-excalibur-wmi.rules

%changelog
* Fri Jan 01 2027 Muhammedsah Fidan <muhammedsahfidan@gmail.com> - 0.6.0-1
- New: safe PC mode (power profile) and RGB lighting pages.
- RGB lighting writes are enabled by default behind a runtime kill switch;
  power profile writes stay opt-in (default off). Both validate input and the
  power mode is verified by read-back.
- Lighting page redesigned after the Windows EXCALIBUR Control Center LED UI.
- udev helper rule grants the users group write access to the gated attributes.

* Sat Oct 17 2026 Muhammedsah Fidan <muhammedsahfidan@gmail.com> - 0.5.8-1
- First published release since 0.5.6 (0.5.7 was prepared but not released — its
  release workflow failed on Qt 6.4): Turkish i18n with a language selector and
  WCAG AA contrast/accessibility fixes, close-to-tray behaviour, a one-command
  install script, a source-archive CI guard, and a Qt 6.4 compatibility fix.

* Sat Oct 17 2026 Muhammedsah Fidan <muhammedsahfidan@gmail.com> - 0.5.7-1
- Track the 0.5.7 release (GUI + DKMS subpackage): Turkish i18n with a language
  selector and WCAG AA contrast/accessibility fixes, close-to-tray behaviour, a
  one-command install script, and a source-archive CI guard.

* Sun Oct 11 2026 Muhammedsah Fidan <muhammedsahfidan@gmail.com> - 0.5.6-1
- Track the 0.5.6 release (GUI + DKMS subpackage).

* Sun Oct 11 2026 Muhammedsah Fidan <muhammedsahfidan@gmail.com> - 0.5.5-1
- Track the 0.5.5 release (GUI + DKMS subpackage).

* Sat Oct 10 2026 Muhammedsah Fidan <muhammedsahfidan@gmail.com> - 0.5.3-1
- Initial RPM packaging prototype (GUI + DKMS subpackage).
