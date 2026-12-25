```` bash
git config core.fileMode false


git config core.autocrlf input
git add --renormalize .

git update-index --chmod=+x path/to/your/file.sh

git push origin main --force-with-lease

````