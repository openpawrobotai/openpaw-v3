import 'package:flutter/material.dart';

import '../constants/app_colors.dart';
import '../constants/app_spacing.dart';
import '../models/pet.dart';
import '../services/pet_service.dart';

/// Add or edit a pet. Pass `existing` to edit (adds a delete action).
class PetFormScreen extends StatefulWidget {
  final Pet? existing;
  const PetFormScreen({super.key, this.existing});

  @override
  State<PetFormScreen> createState() => _PetFormScreenState();
}

class _PetFormScreenState extends State<PetFormScreen> {
  final _pets = PetService();
  late final TextEditingController _name =
      TextEditingController(text: widget.existing?.name ?? '');
  late final TextEditingController _breed =
      TextEditingController(text: widget.existing?.breed ?? '');
  late String _species = widget.existing?.species ?? 'dog';
  late DateTime? _birthday = widget.existing?.birthdayMillis == null
      ? null
      : DateTime.fromMillisecondsSinceEpoch(widget.existing!.birthdayMillis!);
  bool _busy = false;

  bool get _editing => widget.existing != null;

  @override
  void dispose() {
    _name.dispose();
    _breed.dispose();
    super.dispose();
  }

  Future<void> _pickBirthday() async {
    final now = DateTime.now();
    final d = await showDatePicker(
      context: context,
      initialDate: _birthday ?? DateTime(now.year - 2, now.month, now.day),
      firstDate: DateTime(now.year - 30),
      lastDate: now,
    );
    if (d != null) setState(() => _birthday = d);
  }

  Future<void> _save() async {
    if (_name.text.trim().isEmpty) {
      ScaffoldMessenger.of(context)
          .showSnackBar(const SnackBar(content: Text('Give your pet a name')));
      return;
    }
    setState(() => _busy = true);
    final pet = (widget.existing ??
            const Pet(id: '', name: ''))
        .copyWith(
      name: _name.text.trim(),
      species: _species,
      breed: _breed.text.trim(),
      birthdayMillis: _birthday?.millisecondsSinceEpoch,
    );
    try {
      if (_editing) {
        await _pets.updatePet(pet);
      } else {
        await _pets.addPet(pet);
      }
      if (mounted) Navigator.pop(context);
    } catch (_) {
      if (mounted) {
        setState(() => _busy = false);
        ScaffoldMessenger.of(context)
            .showSnackBar(const SnackBar(content: Text("Couldn't save. Try again.")));
      }
    }
  }

  Future<void> _delete() async {
    final ok = await showDialog<bool>(
      context: context,
      builder: (ctx) => AlertDialog(
        title: Text('Remove ${widget.existing!.name}?'),
        actions: [
          TextButton(onPressed: () => Navigator.pop(ctx, false), child: const Text('Cancel')),
          TextButton(onPressed: () => Navigator.pop(ctx, true), child: const Text('Remove')),
        ],
      ),
    );
    if (ok != true) return;
    await _pets.deletePet(widget.existing!.id);
    if (mounted) Navigator.pop(context);
  }

  @override
  Widget build(BuildContext context) {
    return Scaffold(
      appBar: AppBar(
        title: Text(_editing ? 'Edit pet' : 'Add pet'),
        actions: [
          if (_editing)
            IconButton(
                icon: const Icon(Icons.delete_outline), onPressed: _delete),
        ],
      ),
      body: ListView(
        padding: const EdgeInsets.all(AppSpacing.md),
        children: [
          TextField(
            controller: _name,
            textCapitalization: TextCapitalization.words,
            decoration: const InputDecoration(
                labelText: 'Name', prefixIcon: Icon(Icons.pets)),
          ),
          const SizedBox(height: AppSpacing.md),
          Text('Species', style: Theme.of(context).textTheme.bodySmall),
          const SizedBox(height: 6),
          SegmentedButton<String>(
            segments: const [
              ButtonSegment(value: 'dog', label: Text('Dog'), icon: Icon(Icons.pets)),
              ButtonSegment(value: 'cat', label: Text('Cat')),
              ButtonSegment(value: 'other', label: Text('Other')),
            ],
            selected: {_species},
            onSelectionChanged: (s) => setState(() => _species = s.first),
          ),
          const SizedBox(height: AppSpacing.md),
          TextField(
            controller: _breed,
            textCapitalization: TextCapitalization.words,
            decoration: const InputDecoration(
                labelText: 'Breed (optional)', prefixIcon: Icon(Icons.category_outlined)),
          ),
          const SizedBox(height: AppSpacing.md),
          ListTile(
            contentPadding: EdgeInsets.zero,
            leading: const Icon(Icons.cake_outlined, color: AppColors.primary),
            title: const Text('Birthday'),
            subtitle: Text(_birthday == null
                ? 'Not set'
                : '${_birthday!.year}-${_birthday!.month.toString().padLeft(2, '0')}-${_birthday!.day.toString().padLeft(2, '0')}'),
            trailing: const Icon(Icons.chevron_right),
            onTap: _pickBirthday,
          ),
          const SizedBox(height: AppSpacing.lg),
          SizedBox(
            height: 52,
            child: ElevatedButton(
              onPressed: _busy ? null : _save,
              child: _busy
                  ? const SizedBox(
                      height: 22, width: 22,
                      child: CircularProgressIndicator(color: Colors.white, strokeWidth: 2))
                  : Text(_editing ? 'Save' : 'Add pet'),
            ),
          ),
        ],
      ),
    );
  }
}
