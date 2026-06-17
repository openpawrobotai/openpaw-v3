import 'dart:async';
import 'dart:convert';
import 'package:flutter/material.dart';
import 'package:http/http.dart' as http;

import '../constants/app_colors.dart';
import '../constants/app_spacing.dart';
import '../services/robot_store.dart';
import '../services/firmware_service.dart';
import 'robot_control_page.dart';
import 'firmware_update_page.dart';
import 'ble_wifi_setup_page.dart';

/// Real home for the provisioned robot — live status + quick actions, replacing
/// the old mock "Your Robots" cards. Driven by RobotStore + the robot's HTTP API.
class RobotHomePage extends StatefulWidget {
  final RobotProfile robot;
  const RobotHomePage({super.key, required this.robot});

  @override
  State<RobotHomePage> createState() => _RobotHomePageState();
}

class _RobotHomePageState extends State<RobotHomePage> {
  Timer? _poll;
  bool _online = false;
  String _version = '—';
  int _distance = 0;
  double _tempObject = 0;
  bool _laser = false;

  String get _base => 'http://${widget.robot.host}';

  @override
  void initState() {
    super.initState();
    _loadVersion();
    _poll = Timer.periodic(const Duration(seconds: 2), (_) => _fetch());
    _fetch();
  }

  @override
  void dispose() {
    _poll?.cancel();
    super.dispose();
  }

  Future<void> _loadVersion() async {
    try {
      final i = await FirmwareService(widget.robot.host).info();
      if (mounted) setState(() => _version = i.version);
    } catch (_) {}
  }

  Future<void> _fetch() async {
    try {
      final r = await http
          .get(Uri.parse('$_base/status'))
          .timeout(const Duration(seconds: 3));
      if (r.statusCode == 200) {
        final d = jsonDecode(r.body) as Map<String, dynamic>;
        if (mounted) {
          setState(() {
            _online = true;
            _distance = d['distance'] ?? 0;
            _tempObject = (d['temp_object'] ?? 0.0).toDouble();
            _laser = d['laser'] ?? false;
          });
        }
      }
    } catch (_) {
      if (mounted) setState(() => _online = false);
    }
  }

  void _open(Widget page) =>
      Navigator.push(context, MaterialPageRoute(builder: (_) => page));

  @override
  Widget build(BuildContext context) {
    final theme = Theme.of(context);
    return Scaffold(
      appBar: AppBar(title: const Text('OpenPaw'), centerTitle: false),
      body: RefreshIndicator(
        onRefresh: () async {
          await _fetch();
          await _loadVersion();
        },
        child: ListView(
          padding: const EdgeInsets.all(AppSpacing.md),
          children: [
            _robotCard(theme),
            const SizedBox(height: AppSpacing.md),
            _metricsRow(theme),
            const SizedBox(height: AppSpacing.lg),
            Text('Quick actions', style: theme.textTheme.titleMedium),
            const SizedBox(height: AppSpacing.sm),
            _actionsGrid(),
          ],
        ),
      ),
    );
  }

  Widget _robotCard(ThemeData theme) {
    return Container(
      padding: const EdgeInsets.all(AppSpacing.md),
      decoration: BoxDecoration(
        color: theme.cardColor,
        borderRadius: BorderRadius.circular(AppRadius.lg),
        border: Border.all(color: AppColors.divider),
      ),
      child: Row(
        children: [
          Container(
            width: 52,
            height: 52,
            decoration: BoxDecoration(
              color: AppColors.primaryLight,
              borderRadius: BorderRadius.circular(AppRadius.md),
            ),
            child: const Icon(Icons.pets, color: AppColors.primary, size: 28),
          ),
          const SizedBox(width: AppSpacing.md),
          Expanded(
            child: Column(
              crossAxisAlignment: CrossAxisAlignment.start,
              children: [
                Text(widget.robot.name, style: theme.textTheme.titleLarge),
                const SizedBox(height: 4),
                Row(
                  children: [
                    Icon(Icons.circle,
                        size: 9,
                        color: _online ? AppColors.success : AppColors.textTertiary),
                    const SizedBox(width: 6),
                    Text(_online ? 'Online' : 'Offline',
                        style: theme.textTheme.bodySmall),
                    const SizedBox(width: 10),
                    Text('· fw $_version', style: theme.textTheme.bodySmall),
                  ],
                ),
                Text(widget.robot.host, style: theme.textTheme.bodySmall),
              ],
            ),
          ),
        ],
      ),
    );
  }

  Widget _metricsRow(ThemeData theme) {
    return Row(
      children: [
        _metric(theme, Icons.whatshot, 'Object temp',
            _online ? '${_tempObject.toStringAsFixed(1)}°C' : '—'),
        const SizedBox(width: AppSpacing.sm),
        _metric(theme, Icons.straighten, 'Distance',
            _online ? '$_distance mm' : '—'),
        const SizedBox(width: AppSpacing.sm),
        _metric(theme, _laser ? Icons.toggle_on : Icons.toggle_off,
            'Laser', _laser ? 'On' : 'Off'),
      ],
    );
  }

  Widget _metric(ThemeData theme, IconData icon, String label, String value) {
    return Expanded(
      child: Container(
        padding: const EdgeInsets.all(AppSpacing.sm),
        decoration: BoxDecoration(
          color: theme.cardColor,
          borderRadius: BorderRadius.circular(AppRadius.md),
          border: Border.all(color: AppColors.divider),
        ),
        child: Column(
          children: [
            Icon(icon, color: AppColors.primary, size: 20),
            const SizedBox(height: 6),
            Text(value, style: theme.textTheme.titleMedium),
            Text(label,
                style: theme.textTheme.bodySmall, textAlign: TextAlign.center),
          ],
        ),
      ),
    );
  }

  Widget _actionsGrid() {
    final actions = [
      (Icons.videocam, 'Camera & controls', () => _open(
          RobotControlPage(initialIp: widget.robot.host, deviceId: widget.robot.deviceId))),
      (Icons.system_update, 'Firmware', () => _open(
          FirmwareUpdatePage(host: widget.robot.host))),
      (Icons.wifi, 'Wi-Fi setup', () => _open(const BleWifiSetupPage())),
    ];
    return GridView.count(
      crossAxisCount: 3,
      shrinkWrap: true,
      physics: const NeverScrollableScrollPhysics(),
      crossAxisSpacing: AppSpacing.sm,
      mainAxisSpacing: AppSpacing.sm,
      childAspectRatio: 0.95,
      children: [
        for (final a in actions)
          InkWell(
            onTap: a.$3,
            borderRadius: BorderRadius.circular(AppRadius.md),
            child: Container(
              decoration: BoxDecoration(
                color: AppColors.primarySoft,
                borderRadius: BorderRadius.circular(AppRadius.md),
              ),
              child: Column(
                mainAxisAlignment: MainAxisAlignment.center,
                children: [
                  Icon(a.$1, color: AppColors.primary, size: 26),
                  const SizedBox(height: 8),
                  Padding(
                    padding: const EdgeInsets.symmetric(horizontal: 4),
                    child: Text(a.$2,
                        textAlign: TextAlign.center,
                        style: const TextStyle(
                            color: AppColors.textPrimary, fontSize: 12)),
                  ),
                ],
              ),
            ),
          ),
      ],
    );
  }
}
