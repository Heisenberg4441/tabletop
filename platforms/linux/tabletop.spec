%global debug_package %{nil}

Name:           tabletop
Version:        %{?tabletop_version}%{!?tabletop_version:2.1.0}
Release:        1%{?dist}
Summary:        Five classic table games for GNOME and KDE Plasma
License:        LicenseRef-Proprietary
URL:            https://github.com/Heisenberg4441/tabletop
Requires:       hicolor-icon-theme
Recommends:     qt6-qtwayland

%description
Tabletop includes Klondike solitaire, Texas hold'em, blackjack, durak and
pool. It provides native GTK/libadwaita and Qt shells with a shared Swift
engine and supports offline play.

%install
rm -rf %{buildroot}
mkdir -p %{buildroot}
cp -a %{tabletop_root}/. %{buildroot}/

%files
%defattr(-,root,root,-)
%{_bindir}/tabletop
%{_libdir}/tabletop/
%{_datadir}/applications/com.tabletop.games.desktop
%{_datadir}/icons/hicolor/1024x1024/apps/com.tabletop.games.png
