// xLua SignatureLoader compatibility wrapper for ZLua.

using System;
using System.Security.Cryptography;

namespace XLua
{
    public class SignatureLoader : IDisposable
    {
        private readonly LuaEnv.CustomLoader _userLoader;
        private readonly RSACryptoServiceProvider _rsa;
        private readonly SHA1 _sha;
        private readonly int _signatureLength;
        private bool _disposed;

        public SignatureLoader(string publicKey, LuaEnv.CustomLoader loader)
        {
            if (string.IsNullOrEmpty(publicKey))
            {
                throw new ArgumentNullException(nameof(publicKey));
            }

            if (loader == null)
            {
                throw new ArgumentNullException(nameof(loader));
            }

            _rsa = new RSACryptoServiceProvider();
            _rsa.ImportCspBlob(Convert.FromBase64String(publicKey));
            _signatureLength = _rsa.KeySize / 8;
            _sha = new SHA1CryptoServiceProvider();
            _userLoader = loader;
        }

        private byte[] LoadAndVerify(ref string filepath)
        {
            if (_disposed)
            {
                throw new ObjectDisposedException(nameof(SignatureLoader));
            }

            byte[] data = _userLoader(ref filepath);
            if (data == null)
            {
                return null;
            }

            if (data.Length < _signatureLength)
            {
                throw new InvalidProgramException(filepath + " length less than " + _signatureLength + "!");
            }

            byte[] sig = new byte[_signatureLength];
            byte[] fileContent = new byte[data.Length - _signatureLength];
            Array.Copy(data, sig, _signatureLength);
            Array.Copy(data, _signatureLength, fileContent, 0, fileContent.Length);

            if (!_rsa.VerifyData(fileContent, _sha, sig))
            {
                throw new InvalidProgramException(filepath + " has invalid signature!");
            }

            return fileContent;
        }

        public void Dispose()
        {
            if (_disposed)
            {
                return;
            }

            _disposed = true;
            _sha?.Dispose();
            _rsa?.Dispose();
        }

        public static implicit operator LuaEnv.CustomLoader(SignatureLoader signatureLoader)
        {
            return signatureLoader != null ? (LuaEnv.CustomLoader)signatureLoader.LoadAndVerify : null;
        }
    }
}
