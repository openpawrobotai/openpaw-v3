import 'package:flutter/material.dart';

import '../services/robot_store.dart';
import 'robot_home_page.dart';
import 'robot_control_page.dart';
import 'health_screen.dart';
import 'settings_tab.dart';

/// The real app shell: Home / Camera / Settings, driven by the provisioned
/// robot. Tabs are built lazily on first visit (so the camera stream only
/// starts once you open the Camera tab) and kept alive afterwards.
class HomeShell extends StatefulWidget {
  final RobotProfile robot;
  const HomeShell({super.key, required this.robot});

  @override
  State<HomeShell> createState() => _HomeShellState();
}

class _HomeShellState extends State<HomeShell> {
  int _index = 0;
  final List<Widget?> _pages = [null, null, null, null];

  Widget _build(int i) {
    switch (i) {
      case 0:
        return RobotHomePage(robot: widget.robot);
      case 1:
        return RobotControlPage(
            initialIp: widget.robot.host, deviceId: widget.robot.deviceId);
      case 2:
        return HealthScreen(host: widget.robot.host);
      default:
        return SettingsTab(robot: widget.robot);
    }
  }

  @override
  Widget build(BuildContext context) {
    _pages[_index] ??= _build(_index);
    return Scaffold(
      body: IndexedStack(
        index: _index,
        children: List.generate(
            4, (i) => _pages[i] ?? const SizedBox.shrink()),
      ),
      bottomNavigationBar: NavigationBar(
        selectedIndex: _index,
        onDestinationSelected: (i) => setState(() {
          _pages[i] ??= _build(i);
          _index = i;
        }),
        destinations: const [
          NavigationDestination(
              icon: Icon(Icons.pets_outlined),
              selectedIcon: Icon(Icons.pets),
              label: 'Home'),
          NavigationDestination(
              icon: Icon(Icons.videocam_outlined),
              selectedIcon: Icon(Icons.videocam),
              label: 'Camera'),
          NavigationDestination(
              icon: Icon(Icons.auto_awesome_outlined),
              selectedIcon: Icon(Icons.auto_awesome),
              label: 'Insights'),
          NavigationDestination(
              icon: Icon(Icons.settings_outlined),
              selectedIcon: Icon(Icons.settings),
              label: 'Settings'),
        ],
      ),
    );
  }
}
