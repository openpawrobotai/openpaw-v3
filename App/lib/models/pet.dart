/// A pet the robot watches over. Stored in RTDB under users/{uid}/pets/{id}.
class Pet {
  final String id;
  final String name;
  final String species; // dog | cat | other
  final String breed;
  final int? birthdayMillis; // epoch ms, optional
  final String? photoUrl;
  final String notes;

  const Pet({
    required this.id,
    required this.name,
    this.species = 'dog',
    this.breed = '',
    this.birthdayMillis,
    this.photoUrl,
    this.notes = '',
  });

  factory Pet.fromMap(String id, Map<dynamic, dynamic> m) => Pet(
        id: id,
        name: (m['name'] ?? '').toString(),
        species: (m['species'] ?? 'dog').toString(),
        breed: (m['breed'] ?? '').toString(),
        birthdayMillis: m['birthday'] is int ? m['birthday'] as int : null,
        photoUrl: m['photoUrl']?.toString(),
        notes: (m['notes'] ?? '').toString(),
      );

  Map<String, dynamic> toMap() => {
        'name': name,
        'species': species,
        'breed': breed,
        if (birthdayMillis != null) 'birthday': birthdayMillis,
        if (photoUrl != null) 'photoUrl': photoUrl,
        'notes': notes,
      };

  Pet copyWith({
    String? name,
    String? species,
    String? breed,
    int? birthdayMillis,
    String? photoUrl,
    String? notes,
  }) =>
      Pet(
        id: id,
        name: name ?? this.name,
        species: species ?? this.species,
        breed: breed ?? this.breed,
        birthdayMillis: birthdayMillis ?? this.birthdayMillis,
        photoUrl: photoUrl ?? this.photoUrl,
        notes: notes ?? this.notes,
      );

  /// Human-friendly age from the birthday, or null if unset.
  String? get ageLabel {
    if (birthdayMillis == null) return null;
    final born = DateTime.fromMillisecondsSinceEpoch(birthdayMillis!);
    final now = DateTime.now();
    int months = (now.year - born.year) * 12 + (now.month - born.month);
    if (now.day < born.day) months -= 1;
    if (months < 0) months = 0;
    if (months < 12) return '$months mo';
    final years = months ~/ 12;
    final rem = months % 12;
    return rem == 0 ? '$years yr' : '$years yr $rem mo';
  }
}
