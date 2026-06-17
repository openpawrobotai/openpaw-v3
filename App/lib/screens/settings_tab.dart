import 'package:flutter/material.dart';
import 'package:firebase_auth/firebase_auth.dart';
import 'package:provider/provider.dart';

import '../constants/app_colors.dart';
import '../services/auth_service.dart';
import '../services/robot_store.dart';
import '../services/theme_provider.dart';
import 'firmware_update_page.dart';
import 'ble_wifi_setup_page.dart';

/// Real settings for the provisioned robot — replaces the mock account screen.
class SettingsTab extends StatelessWidget {
  final RobotProfile robot;
  const SettingsTab({super.key, required this.robot});

  void _open(BuildContext context, Widget page) =>
      Navigator.push(context, MaterialPageRoute(builder: (_) => page));

  Future<void> _forget(BuildContext context) async {
    final ok = await showDialog<bool>(
      context: context,
      builder: (ctx) => AlertDialog(
        title: const Text('Forget this robot?'),
        content: const Text(
            "You'll need to set it up over Bluetooth again to reconnect."),
        actions: [
          TextButton(
              onPressed: () => Navigator.pop(ctx, false),
              child: const Text('Cancel')),
          TextButton(
              onPressed: () => Navigator.pop(ctx, true),
              child: const Text('Forget')),
        ],
      ),
    );
    if (ok != true || !context.mounted) return;
    await RobotStore.clear();
    if (!context.mounted) return;
    Navigator.of(context).pushAndRemoveUntil(
      MaterialPageRoute(builder: (_) => const BleWifiSetupPage()),
      (_) => false,
    );
  }

  @override
  Widget build(BuildContext context) {
    final theme = Theme.of(context);
    final themeProvider = Provider.of<ThemeProvider>(context);
    final user = FirebaseAuth.instance.currentUser;
    return Scaffold(
      appBar: AppBar(title: const Text('Settings')),
      body: ListView(
        padding: const EdgeInsets.all(16),
        children: [
          _section(theme, 'Account'),
          ListTile(
            leading: CircleAvatar(
              backgroundColor: AppColors.primaryLight,
              backgroundImage:
                  (user?.photoURL != null) ? NetworkImage(user!.photoURL!) : null,
              child: user?.photoURL == null
                  ? const Icon(Icons.person, color: AppColors.primary)
                  : null,
            ),
            title: Text(user?.displayName?.isNotEmpty == true
                ? user!.displayName!
                : 'OpenPaw user'),
            subtitle: Text(user?.email ?? ''),
          ),

          const SizedBox(height: 20),
          _section(theme, 'Robot'),
          _infoTile(Icons.pets, robot.name, robot.host),
          _navTile(Icons.system_update, 'Firmware update',
              () => _open(context, FirmwareUpdatePage(host: robot.host))),
          _navTile(Icons.wifi, 'Set up Wi-Fi again',
              () => _open(context, const BleWifiSetupPage())),

          const SizedBox(height: 20),
          _section(theme, 'Preferences'),
          SwitchListTile(
            secondary: const Icon(Icons.dark_mode_outlined, color: AppColors.primary),
            title: const Text('Dark mode'),
            value: themeProvider.isDarkMode,
            onChanged: themeProvider.toggleTheme,
            activeColor: AppColors.primary,
          ),

          const SizedBox(height: 20),
          _section(theme, 'Robot management'),
          ListTile(
            leading: const Icon(Icons.link_off, color: AppColors.error),
            title: const Text('Forget this robot',
                style: TextStyle(color: AppColors.error)),
            onTap: () => _forget(context),
          ),

          const SizedBox(height: 20),
          _section(theme, 'About'),
          const ListTile(
            leading: Icon(Icons.info_outline, color: AppColors.primary),
            title: Text('OpenPaw'),
            subtitle: Text('Home presence AI companion'),
          ),
          ListTile(
            leading: const Icon(Icons.logout, color: AppColors.textSecondary),
            title: const Text('Sign out'),
            // authStateChanges fires -> AuthGate returns to the sign-in screen.
            onTap: () => AuthService().signOut(),
          ),
        ],
      ),
    );
  }

  Widget _section(ThemeData theme, String title) => Padding(
        padding: const EdgeInsets.only(bottom: 8, top: 4),
        child: Text(title,
            style: theme.textTheme.bodySmall
                ?.copyWith(fontWeight: FontWeight.w700, color: AppColors.textSecondary)),
      );

  Widget _infoTile(IconData icon, String title, String subtitle) => ListTile(
        leading: Icon(icon, color: AppColors.primary),
        title: Text(title),
        subtitle: Text(subtitle),
      );

  Widget _navTile(IconData icon, String title, VoidCallback onTap) => ListTile(
        leading: Icon(icon, color: AppColors.primary),
        title: Text(title),
        trailing: const Icon(Icons.chevron_right),
        onTap: onTap,
      );
}
