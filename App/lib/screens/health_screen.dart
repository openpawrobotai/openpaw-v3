import 'package:flutter/material.dart';
import 'package:http/http.dart' as http;

import '../constants/app_colors.dart';
import '../constants/app_spacing.dart';
import '../models/pet.dart';
import '../services/pet_service.dart';
import '../services/gemini_service.dart';
import '../services/insight_service.dart';

/// AI camera insights — grabs a still from the robot, asks Gemini what the pet
/// is doing / how it looks, and keeps a history. The OpenPaw differentiator.
class HealthScreen extends StatefulWidget {
  final String host; // robot LAN IP
  const HealthScreen({super.key, required this.host});

  @override
  State<HealthScreen> createState() => _HealthScreenState();
}

class _HealthScreenState extends State<HealthScreen> {
  final _gemini = GeminiService();
  final _insights = InsightService();
  Pet? _selected;
  bool _busy = false;
  String? _latest;
  String? _error;

  String _prompt(Pet? pet) {
    final who = pet == null
        ? 'the pet'
        : '${pet.name}, a ${pet.species}${pet.breed.isNotEmpty ? ' (${pet.breed})' : ''}';
    return "You are a warm, concise pet-wellbeing assistant. This is a still photo "
        "from $who's home camera. In 2-3 short sentences, say what the pet appears "
        "to be doing and any wellbeing notes (posture, alertness, surroundings). "
        "If no pet is clearly visible, say so gently. End with: 'Not veterinary advice.'";
  }

  Future<void> _analyze(List<Pet> pets) async {
    setState(() {
      _busy = true;
      _error = null;
      _latest = null;
    });
    try {
      final res = await http
          .get(Uri.parse('http://${widget.host}/capture'))
          .timeout(const Duration(seconds: 15));
      if (res.statusCode != 200 || res.bodyBytes.isEmpty) {
        throw "Couldn't get a camera frame from the robot.";
      }
      final pet = _selected ?? (pets.isNotEmpty ? pets.first : null);
      final text = await _gemini.analyzeImage(res.bodyBytes, _prompt(pet));
      await _insights.add(text, pet?.name ?? 'Pet');
      if (mounted) setState(() => _latest = text);
    } catch (e) {
      if (mounted) setState(() => _error = e.toString());
    } finally {
      if (mounted) setState(() => _busy = false);
    }
  }

  @override
  Widget build(BuildContext context) {
    final theme = Theme.of(context);
    return Scaffold(
      appBar: AppBar(title: const Text('Insights')),
      body: StreamBuilder<List<Pet>>(
        stream: PetService().watchPets(),
        builder: (context, snap) {
          final pets = snap.data ?? const <Pet>[];
          _selected ??= pets.isNotEmpty ? pets.first : null;
          return ListView(
            padding: const EdgeInsets.all(AppSpacing.md),
            children: [
              if (!_gemini.configured)
                _banner(Icons.key_off, AppColors.warning,
                    'AI key not set — build with --dart-define=GEMINI_API_KEY=…'),
              if (pets.length > 1) ...[
                Text('Pet', style: theme.textTheme.bodySmall),
                DropdownButton<Pet>(
                  isExpanded: true,
                  value: _selected,
                  items: [
                    for (final p in pets)
                      DropdownMenuItem(value: p, child: Text(p.name)),
                  ],
                  onChanged: (p) => setState(() => _selected = p),
                ),
                const SizedBox(height: AppSpacing.sm),
              ],
              SizedBox(
                height: 52,
                child: ElevatedButton.icon(
                  onPressed: (_busy || !_gemini.configured) ? null : () => _analyze(pets),
                  icon: _busy
                      ? const SizedBox(
                          height: 20, width: 20,
                          child: CircularProgressIndicator(color: Colors.white, strokeWidth: 2))
                      : const Icon(Icons.auto_awesome),
                  label: Text(_busy
                      ? 'Looking…'
                      : 'Check on ${_selected?.name ?? 'your pet'}'),
                ),
              ),
              if (_error != null) ...[
                const SizedBox(height: AppSpacing.md),
                _banner(Icons.error_outline, AppColors.error, _error!),
              ],
              if (_latest != null) ...[
                const SizedBox(height: AppSpacing.md),
                _insightCard(theme, _latest!, 'Just now'),
              ],
              const SizedBox(height: AppSpacing.lg),
              Text('Recent insights', style: theme.textTheme.titleMedium),
              const SizedBox(height: AppSpacing.sm),
              StreamBuilder<List<Insight>>(
                stream: _insights.watch(),
                builder: (context, isnap) {
                  final items = isnap.data ?? const <Insight>[];
                  if (items.isEmpty) {
                    return Text('No insights yet — tap the button above.',
                        style: theme.textTheme.bodySmall);
                  }
                  return Column(
                    children: [
                      for (final i in items.take(20))
                        _insightCard(theme, i.text, '${i.petName} · ${_ago(i.time)}'),
                    ],
                  );
                },
              ),
            ],
          );
        },
      ),
    );
  }

  String _ago(DateTime t) {
    final d = DateTime.now().difference(t);
    if (d.inMinutes < 1) return 'just now';
    if (d.inMinutes < 60) return '${d.inMinutes}m ago';
    if (d.inHours < 24) return '${d.inHours}h ago';
    return '${d.inDays}d ago';
  }

  Widget _insightCard(ThemeData theme, String text, String meta) {
    return Container(
      width: double.infinity,
      margin: const EdgeInsets.only(bottom: AppSpacing.sm),
      padding: const EdgeInsets.all(AppSpacing.md),
      decoration: BoxDecoration(
        color: theme.cardColor,
        borderRadius: BorderRadius.circular(AppRadius.md),
        border: Border.all(color: AppColors.divider),
      ),
      child: Column(
        crossAxisAlignment: CrossAxisAlignment.start,
        children: [
          Row(children: [
            const Icon(Icons.auto_awesome, color: AppColors.primary, size: 16),
            const SizedBox(width: 6),
            Text(meta, style: theme.textTheme.bodySmall),
          ]),
          const SizedBox(height: 6),
          Text(text, style: theme.textTheme.bodyMedium),
        ],
      ),
    );
  }

  Widget _banner(IconData icon, Color color, String text) {
    return Container(
      padding: const EdgeInsets.all(AppSpacing.sm),
      decoration: BoxDecoration(
        color: color.withValues(alpha: 0.12),
        borderRadius: BorderRadius.circular(AppRadius.sm),
      ),
      child: Row(children: [
        Icon(icon, color: color, size: 18),
        const SizedBox(width: 8),
        Expanded(child: Text(text, style: TextStyle(color: color))),
      ]),
    );
  }
}
