# Package of the Lenovo Legion Linux Toolkit for Fedora, the same files as the Arch package (LenovoLegion-archpkg/PKGBUILD)
# and the Debian package (debian/): the program in /opt/<package>-<version> (symlink /opt/LenovoLegion), the kernel
# modules by DKMS. Built by fedora/build-rpm.sh: the version from the git tag (pkgver, legion_version for a release).
# CUDA: nvml.h and the stub library of cuda-nvml-devel (NVIDIA repository).

%{!?pkgver: %global pkgver 0.0.0}
%global cuda_version 13.5
%global optdir /opt/%{name}-%{version}
%global dkmsdir %{_usrsrc}/LenovoLegion-%{version}

# Built by qmake and cargo without the debug information of the Fedora flags
%global debug_package %{nil}

# libnvidia-ml.so.1 of the NVIDIA module is a part of the driver (RPM Fusion), not a dependency of the package; the
# libraries in /opt are private (rpath $ORIGIN)
%global __requires_exclude ^(libnvidia-ml\\.so.*|libLenovoLegionMessages\\.so.*)$
%global __provides_exclude_from ^/opt/.*$

Name:           lenovo-legion-linux-toolkit
Version:        %{pkgver}
Release:        1%{?dist}
Summary:        Control of Lenovo Legion laptops: power, fans, lights, CPU and GPU
License:        GPL-2.0-only AND GPL-2.0-or-later
URL:            https://github.com/bolekjar/lenovo-legion-linux-toolkit
Source0:        %{name}-%{version}.tar.gz
ExclusiveArch:  x86_64

BuildRequires:  binutils
BuildRequires:  gcc-c++
BuildRequires:  make
BuildRequires:  pkgconf
BuildRequires:  qt6-qtbase-devel
BuildRequires:  qt6-qtdeclarative-devel
BuildRequires:  qt6-qt5compat-devel
BuildRequires:  protobuf-devel
BuildRequires:  protobuf-compiler
BuildRequires:  hidapi-devel
BuildRequires:  systemd-devel
BuildRequires:  systemd-rpm-macros
BuildRequires:  cargo
BuildRequires:  rust
BuildRequires:  cuda-nvml-devel-%(echo %{cuda_version} | tr . -)

Requires:       dkms
Requires:       qt6-qtdeclarative
# SVG icons of the GUI (image format plugin)
Requires:       qt6-qtsvg
Requires:       systemd-udev
Recommends:     kernel-devel
%{?systemd_requires}

%description
Lenovo Legion Linux Toolkit controls Lenovo Legion notebooks: power modes, CPU
and GPU power limits, fan curves, keyboard lights, battery, CPU frequencies and
voltage offsets, hardware monitoring and a power assistant.

It contains the kernel modules (DKMS), the daemon with its modules, the GUI, the
notification agent of the sessions and the command line tool. The NVIDIA GPU
module needs the NVIDIA driver at run time.

%prep
%autosetup

%build
export CUDA_PATH=/usr/local/cuda-%{cuda_version}
# Version of the application: a release (the tag), between the releases 0.0.0 (.qmake.conf)
export LEGION_VERSION=%{?legion_version}
export CARGO_HOME=$PWD/build/cargo-home
mkdir -p build/qt
cd build/qt
%{qmake_qt6} ../../LenovoLegion
%make_build
cd ../..
cargo build --release --manifest-path lenovo-legion-cli/Cargo.toml --target-dir build/cargo

%install
# daemon, its modules, GUI, agent (without the directories of the build: settings and logs are in /var and $HOME)
install -d %{buildroot}%{optdir}
cp -r build/qt/Installation/. %{buildroot}%{optdir}/
rm -rf %{buildroot}%{optdir}/log %{buildroot}%{optdir}/data
# daemon modules (.so) are loaded by the root daemon: root only, the daemon refuses group/other writable files
chmod 755 %{buildroot}%{optdir}/modules
chmod 644 %{buildroot}%{optdir}/modules/*.so
install -m 755 build/cargo/release/lenovo-legion-cli %{buildroot}%{optdir}/
# without the debug package the binaries are not stripped by rpmbuild
find %{buildroot}%{optdir} -type f -exec sh -c 'readelf -h "$1" >/dev/null 2>&1 && strip --strip-unneeded "$1"' _ {} \;
install -m 755 LenovoLegion-dkms/rapl-readonly.sh %{buildroot}%{optdir}/
install -m 755 LenovoLegion/LenovoLegion-Daemon/lenovo-legion-setup.sh %{buildroot}%{optdir}/
install -m 755 LenovoLegion/LenovoLegion-Daemon/lenovo-legion-cleanup.sh %{buildroot}%{optdir}/
ln -s %{name}-%{version} %{buildroot}/opt/LenovoLegion

# kernel modules: sources for DKMS, the version of the package is also the version of the modules
install -d %{buildroot}%{dkmsdir}
cp -r LenovoLegion-dkms/* %{buildroot}%{dkmsdir}/
sed -i 's/^PACKAGE_VERSION=.*/PACKAGE_VERSION="%{version}"/' %{buildroot}%{dkmsdir}/dkms.conf

# system configuration
install -D -m 644 LenovoLegion-dkms/blacklist-lenovo-legion.conf %{buildroot}%{_sysconfdir}/modprobe.d/blacklist-lenovo-legion.conf
install -D -m 644 LenovoLegion-dkms/99-rapl-readonly.rules %{buildroot}%{_udevrulesdir}/99-rapl-readonly.rules
install -D -m 644 LenovoLegion/LenovoLegion-Daemon/lenovo-legion-daemon.service %{buildroot}%{_unitdir}/lenovo-legion-daemon.service
install -d %{buildroot}%{_presetdir}
echo "enable lenovo-legion-daemon.service" > %{buildroot}%{_presetdir}/80-lenovo-legion.preset
install -D -m 644 LenovoLegion/LenovoLegion-Daemon/lenovo-legion.sysusers %{buildroot}%{_sysusersdir}/lenovo-legion.conf
install -d %{buildroot}%{_tmpfilesdir}
printf 'd /var/lib/lenovo-legion 2750 root legion -\nd /var/log/lenovo-legion 2750 root legion -\nd %s/modules 0755 root root -\n' \
    "%{optdir}" > %{buildroot}%{_tmpfilesdir}/lenovo-legion.conf
install -D -m 644 LenovoLegion/LenovoLegion-Daemon/io.github.bolekjar.LenovoLegion.conf \
    %{buildroot}%{_datadir}/dbus-1/system.d/io.github.bolekjar.LenovoLegion.conf
install -D -m 644 LenovoLegion/LenovoLegion-Agent/lenovo-legion-agent.desktop %{buildroot}%{_sysconfdir}/xdg/autostart/lenovo-legion-agent.desktop
install -D -m 644 LenovoLegion/LenovoLegion-Application/LenovoLegion.desktop %{buildroot}%{_datadir}/applications/LenovoLegion.desktop
install -D -m 644 LenovoLegion/LenovoLegion-Application/io.github.bolekjar.LenovoLegion.metainfo.xml \
    %{buildroot}%{_metainfodir}/io.github.bolekjar.LenovoLegion.metainfo.xml
install -D -m 644 LenovoLegion/LenovoLegion-Application/LenovoLegionIco.png \
    %{buildroot}%{_datadir}/icons/hicolor/256x256/apps/io.github.bolekjar.LenovoLegion.png

%post
# group legion before the directories of the settings and the logs (they are of the group)
systemd-sysusers %{_sysusersdir}/lenovo-legion.conf || :
%tmpfiles_create lenovo-legion.conf

# kernel modules of this version for the running kernel (new kernels: AUTOINSTALL of dkms.conf)
dkms add -m LenovoLegion -v %{version} -q --rpm_safe_upgrade || :
dkms install -m LenovoLegion -v %{version} -q --rpm_safe_upgrade || :

# The service is enabled by its preset (80-lenovo-legion.preset; systemd applies the presets at the end of the
# transaction, an enable here would be undone by the default preset "disable"), started after a restart: it needs the
# kernel modules and the blacklist
%systemd_post lenovo-legion-daemon.service

# Up to 2.32 the service was wanted by graphical.target: enabled again for multi-user.target (only an enabled one)
if [ -L /etc/systemd/system/graphical.target.wants/lenovo-legion-daemon.service ]; then
    systemctl reenable lenovo-legion-daemon.service >/dev/null 2>&1 || :
fi

# User who installed the package (sudo dnf, pkexec, or the user of the local graphical session: GNOME Software) to the
# group legion
/opt/LenovoLegion/lenovo-legion-setup.sh --installing-user -y || :

echo "==> Restart the system to use Lenovo Legion Linux Toolkit: the kernel modules and the daemon are loaded at the boot"
echo "    (the application shows 'Restart needed' while an older daemon or kernel module runs)."

%preun
# Removal (not an upgrade): the changes of the system which stay without the toolkit undone while the daemon and the
# kernel modules still run (the drop-ins of the toolkit, the iGPU mode of the firmware back to Default)
if [ $1 -eq 0 ]; then
    /opt/LenovoLegion/lenovo-legion-cleanup.sh || :
fi
%systemd_preun lenovo-legion-daemon.service
# kernel modules of this version (also on an upgrade: the new version has its own)
dkms remove -m LenovoLegion -v %{version} --all -q --rpm_safe_upgrade || :

%files
%license LICENSE
%doc README.md
%{optdir}
/opt/LenovoLegion
%{dkmsdir}
%config(noreplace) %{_sysconfdir}/modprobe.d/blacklist-lenovo-legion.conf
%config(noreplace) %{_sysconfdir}/xdg/autostart/lenovo-legion-agent.desktop
%{_udevrulesdir}/99-rapl-readonly.rules
%{_unitdir}/lenovo-legion-daemon.service
%{_presetdir}/80-lenovo-legion.preset
%{_sysusersdir}/lenovo-legion.conf
%{_tmpfilesdir}/lenovo-legion.conf
%{_datadir}/dbus-1/system.d/io.github.bolekjar.LenovoLegion.conf
%{_datadir}/applications/LenovoLegion.desktop
%{_metainfodir}/io.github.bolekjar.LenovoLegion.metainfo.xml
%{_datadir}/icons/hicolor/256x256/apps/io.github.bolekjar.LenovoLegion.png

%changelog
* Sat Dec 19 2026 Jaroslav Bolek <jaroslav.bolek@gmail.com> - 2.31.5-1
- Package for Fedora; the version of the package is taken from the git tag by fedora/build-rpm.sh
